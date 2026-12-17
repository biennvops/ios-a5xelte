#!/usr/bin/env python3
"""Bake an iOS app (or TrollStore + ldid) into the herolte root image.

  install-app-to-root.py HFSX_MOUNT APP_SRC [--ldid LDID --ldid-version VER]
  install-app-to-root.py --validate-only APP_SRC [--ldid LDID]

APP_SRC is a NAME.app folder, an .ipa (zip with Payload/NAME.app), or a
.tar/.tar.gz holding either. Every Mach-O is checked for a plain arm64 slice
(the Exynos 8890 lacks PAC, so arm64e-only binaries are refused) and against
FairPlay encryption (App Store downloads cannot run on this port).

Regular apps are copied to HFSX_MOUNT/Applications/NAME.app as root:wheel so
LaunchServices seeds them at boot.

TrollStore.app (identified by an embedded trollstorehelper) requires a real
MobileContainerManager bundle container (/private/var/containers/Bundle/Application/
<UUID>/TrollStore.app) so _trollStorePath() / _getLdidPath() work. Instead of
placing it in /Applications, it is staged under HFSX_MOUNT/private/var/herolte/
trollstore/ (TrollStore.tar, trollstorehelper, and optional ldid + ldid.version)
for hero-run to register once via `trollstorehelper install-trollstore` on first boot.
"""
import argparse
import os
import shutil
import struct
import sys
import tarfile
import tempfile
import zipfile

LC_ENCRYPTION_INFO, LC_ENCRYPTION_INFO_64 = 0x21, 0x2c
CPU_TYPE_ARM64 = 0x0100000c
DEFAULT_LDID_VERSION = 'v2.1.5-procursus7-new'


def macho_slices(data):
    """(cputype, cpusubtype, offset) of each Mach-O in data, [] if it is not one."""
    if len(data) < 8:
        return []
    magic = struct.unpack_from('>I', data, 0)[0]
    if magic in (0xcafebabe, 0xcafebabf):          # fat, big-endian header
        n = struct.unpack_from('>I', data, 4)[0]
        wide = magic == 0xcafebabf
        out = []
        for i in range(min(n, 16)):
            if wide:
                ct, st, off = struct.unpack_from('>IIQ', data, 8 + i * 32)
            else:
                ct, st, off = struct.unpack_from('>III', data, 8 + i * 20)
            out.append((ct, st & 0xffffff, off))
        return out
    if struct.unpack_from('<I', data, 0)[0] in (0xfeedfacf, 0xfeedface):
        ct, st = struct.unpack_from('<II', data, 4)
        return [(ct, st & 0xffffff, 0)]
    return []


def macho_encrypted(data, off):
    magic, _, _, _, ncmds = struct.unpack_from('<IIIII', data, off)
    p = off + (32 if magic == 0xfeedfacf else 28)
    for _ in range(ncmds):
        cmd, size = struct.unpack_from('<II', data, p)
        if cmd in (LC_ENCRYPTION_INFO, LC_ENCRYPTION_INFO_64) and struct.unpack_from('<I', data, p + 16)[0] != 0:
            return True
        p += size
    return False


def validate_macho_file(path, label):
    with open(path, 'rb') as f:
        data = f.read()
    slices = macho_slices(data)
    if not slices:
        sys.exit(f'{label}: not a Mach-O executable')
    arm64 = [s for s in slices if s[0] == CPU_TYPE_ARM64 and s[1] != 2]  # 2: arm64e, PAC the S7 lacks
    if not arm64:
        sys.exit(f'{label}: no plain arm64 code (only {[hex(s[0]) for s in slices]}); it cannot run on the S7')
    if any(macho_encrypted(data, s[2]) for s in arm64):
        sys.exit(f'{label}: encrypted (FairPlay, an App Store download): this port cannot run it')


def find_bundle(src):
    """(name, dir, tmp_to_clean) of the single .app inside APP_SRC."""
    if os.path.isdir(src):
        name = os.path.basename(os.path.normpath(src))
        if not name.endswith('.app'):
            sys.exit(f'{src}: not an .app folder')
        return name, src, None
    tmp = tempfile.mkdtemp(prefix='bakeapp')
    try:
        if zipfile.is_zipfile(src):
            with zipfile.ZipFile(src) as z:
                z.extractall(tmp)
        elif tarfile.is_tarfile(src):
            with tarfile.open(src) as t:
                try:
                    t.extractall(tmp, filter='tar')   # Python 3.12+
                except TypeError:
                    t.extractall(tmp)
        else:
            sys.exit(f'{src}: not an .app folder, .ipa or .tar(.gz)')
        apps = []
        for root, dirs, _ in os.walk(tmp):
            for d in list(dirs):
                if d.endswith('.app'):
                    apps.append(os.path.join(root, d))
                    dirs.remove(d)
        if len(apps) != 1:
            found = [os.path.relpath(a, tmp) for a in apps] or ['none']
            sys.exit(f'{src}: expected exactly one .app inside, found {found}')
        return os.path.basename(apps[0]), apps[0], tmp
    except BaseException:
        shutil.rmtree(tmp, ignore_errors=True)
        raise


def validate_bundle(name, appdir):
    """Exit unless every Mach-O has a plain arm64 slice and none is encrypted."""
    machos = 0
    for root, _, names in os.walk(appdir):
        for n in names:
            full = os.path.join(root, n)
            if os.path.islink(full):
                continue
            with open(full, 'rb') as f:
                data = f.read()
            slices = macho_slices(data)
            if not slices:
                continue
            machos += 1
            rel = os.path.relpath(full, appdir)
            arm64 = [s for s in slices if s[0] == CPU_TYPE_ARM64 and s[1] != 2]
            if not arm64:
                sys.exit(f'{name}/{rel}: no plain arm64 code (only {[hex(s[0]) for s in slices]}); it cannot run on the S7')
            if any(macho_encrypted(data, s[2]) for s in arm64):
                sys.exit(f'{name}/{rel}: encrypted (FairPlay, an App Store download): this port cannot run it')
    if machos == 0:
        sys.exit(f'{name}: no Mach-O executable found')
    return machos


def chown_root(path, follow=True):
    if os.geteuid() != 0:
        return
    if follow:
        os.chown(path, 0, 0)
    else:
        os.lchown(path, 0, 0)


def stage_trollstore(root, src, appdir, machos, ldid_path, ldid_version):
    """Stage TrollStore.tar + trollstorehelper (+ optional ldid) for first-boot MCM registration."""
    stage = os.path.join(root, 'private', 'var', 'herolte', 'trollstore')
    os.makedirs(stage, mode=0o755, exist_ok=True)
    for d in (os.path.join(root, 'private', 'var', 'herolte'), stage):
        chown_root(d)
        os.chmod(d, 0o755)

    tar_dst = os.path.join(stage, 'TrollStore.tar')
    if os.path.isfile(src) and tarfile.is_tarfile(src):
        shutil.copy2(src, tar_dst)
    else:
        with tarfile.open(tar_dst, 'w:gz') as tf:
            tf.add(appdir, arcname='TrollStore.app')
    chown_root(tar_dst)
    os.chmod(tar_dst, 0o644)

    helper_src = os.path.join(appdir, 'trollstorehelper')
    helper_dst = os.path.join(stage, 'trollstorehelper')
    shutil.copy2(helper_src, helper_dst)
    chown_root(helper_dst)
    os.chmod(helper_dst, 0o755)

    extra = ''
    if ldid_path:
        ldid_dst = os.path.join(stage, 'ldid')
        shutil.copy2(ldid_path, ldid_dst)
        chown_root(ldid_dst)
        os.chmod(ldid_dst, 0o755)
        ver_dst = os.path.join(stage, 'ldid.version')
        with open(ver_dst, 'w', encoding='utf-8') as f:
            f.write((ldid_version or DEFAULT_LDID_VERSION).strip() + '\n')
        chown_root(ver_dst)
        os.chmod(ver_dst, 0o644)
        extra = f' + ldid ({(ldid_version or DEFAULT_LDID_VERSION).strip()})'

    marker = os.path.join(stage, '.installed')
    if os.path.exists(marker):
        os.unlink(marker)

    print(f'TrollStore.app: staged in /private/var/herolte/trollstore for first-boot MCM install '
          f'({machos} Mach-O, plain arm64{extra})')


def main():
    p = argparse.ArgumentParser(description='Validate and bake an iOS app or TrollStore into a herolte root image.')
    p.add_argument('args', nargs='+', help='HFSX_MOUNT APP_SRC (or APP_SRC with --validate-only)')
    p.add_argument('--validate-only', action='store_true', help='Only validate Mach-O slices; do not install')
    p.add_argument('--ldid', help='Optional opa334 ldid binary to stage alongside TrollStore')
    p.add_argument('--ldid-version', default=DEFAULT_LDID_VERSION, help='Version string for ldid.version')
    ns = p.parse_args()

    if ns.validate_only:
        if len(ns.args) != 1:
            sys.exit('usage: install-app-to-root.py --validate-only APP_SRC [--ldid LDID]')
        root, src = None, ns.args[0]
    else:
        if len(ns.args) != 2 or os.geteuid() != 0:
            sys.exit('usage (as root): install-app-to-root.py HFSX_MOUNT APP_SRC [--ldid LDID --ldid-version VER]')
        root, src = ns.args
        if not os.path.isfile(os.path.join(root, 'sbin', 'launchd')):
            sys.exit(f'not a staged root: {root}')

    name, appdir, tmp = find_bundle(src)
    try:
        machos = validate_bundle(name, appdir)
        if ns.ldid:
            validate_macho_file(ns.ldid, 'ldid')
        is_trollstore = (name == 'TrollStore.app' and os.path.isfile(os.path.join(appdir, 'trollstorehelper')))
        if ns.validate_only:
            kind = 'TrollStore (MCM first-boot stage)' if is_trollstore else 'standard /Applications app'
            extra = ' + ldid OK' if ns.ldid else ''
            print(f'{name}: valid {kind} ({machos} Mach-O, plain arm64, none FairPlay-encrypted{extra})')
            return
        if is_trollstore:
            stage_trollstore(root, src, appdir, machos, ns.ldid, ns.ldid_version)
            return
        dest = os.path.join(root, 'Applications', name)
        if os.path.exists(dest):
            shutil.rmtree(dest)
        shutil.copytree(appdir, dest, symlinks=True)
        for r, dirs, names in os.walk(dest):
            chown_root(r)
            os.chmod(r, 0o755)
            for n in names:
                full = os.path.join(r, n)
                if os.path.islink(full):
                    chown_root(full, follow=False)
                    continue
                with open(full, 'rb') as f:
                    data = f.read()
                chown_root(full)
                os.chmod(full, 0o755 if macho_slices(data) else 0o644)
        print(f'{name}: baked into /Applications ({machos} Mach-O, plain arm64, none FairPlay-encrypted)')
    finally:
        if tmp:
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    main()
