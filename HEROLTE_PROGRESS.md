# HEROLTE (Galaxy S7 SM-G930F, Exynos 8890): progreso

Registrar por separado: compilación, marcadores recuperados, lo que se ve en
pantalla y comportamiento de iOS. Plan y mapa de hardware en
`docs/herolte-bringup.md`.

## 2026-10-20

- Dispositivo: SM-G930F, bootloader desbloqueado, TWRP instalado.
- `shim/herolte/probe.S` + `probe.c` compilados con Arm GNU Toolchain 14.2.rel1
  (`aarch64-none-elf`): Image de 10.784 bytes, solo relocaciones PC-relativas
  (ADR_PREL_PG_HI21, ADD_ABS_LO12_NC, CALL26), sin llamadas a librería.
  **Solo compilación**; no se ejecutó en el teléfono.
- `tools/herolte-pack-boot.py` probado con una imagen BOOT sintética
  (página de 2048, DTBH v2 con chip 8890): conserva DTBH y ramdisk, copia
  `text_offset`/flags del kernel de stock, recalcula el SHA-1 del header.
  Todavía no se probó con el BOOT real del S7.
- BOOT del teléfono (custom ROM, no stock), leído con `dd` desde TWRP:
  partición de 41.943.040 bytes, página 2048, kernel arm64 sin comprimir de
  38 MB con `text_offset=0x80000`, DTBH v2 con 3 DTB Exynos 8890
  (hw_rev 4–7, 8, 9). DTB: RAM `0x80000000+0x7e400000` y `0x880000000+2G`,
  initrd en `0x82000000`, reservas TIMA `0xb1000000`, ION desde
  `0xc0000000`, módem `0xf0000000`. `0xe2a00000` cae en un hueco libre.
- `probe-boot.img` armado desde ese BOOT (1.495.056 bytes).
- **Primera prueba en el teléfono (reporte del usuario):** el probe muestra
  texto blanco sobre el logo y la cuenta "TWRP EN 60 S"; al terminar, el
  teléfono reinicia solo a TWRP. Prueba que S-Boot ejecuta nuestro Image
  (header arm64 + DTBH correctos), que el framebuffer `0xe2a00000` con el HW
  trigger de DECON_F funciona, que CNTPCT avanza y que el reinicio a
  recovery por PMU `0x105c0000` (INFORM2/INFORM3/SWRESET) funciona.
- **Foto del probe:** EL 1; SCTLR `0x30c5183e` (MMU off); FDT `0x8a000000`;
  IMAGE `0x800bc000`; MIDR `0x410fd034` (Cortex-A53 r0p4); MPIDR
  `0x80000100`; MMFR0 `0x1122` (sin 16 KiB); PFR0 `0x2222`; ISAR0 `0x11120`
  (AES/SHA1/SHA2/CRC32, **sin LSE**); CNTFRQ **0** (como el A5: frecuencia
  desde el ADT, 26 MHz); DECON trigger previo `0x12b0`; initrd
  `0x89000000..0x890dbf7e` (el ramdisk de la ROM).
- Consecuencia: entre initrd y FDT hay 16 MiB, poco para el payload de XNU.
  `xnu_boot` ahora busca el payload pegado a su Image
  (`herolte-pack-boot.py --append`) y usa el initrd solo como alternativa.
- Serie de parches normalizada sobre `xnu-8796.141.3` (ver
  `docs/herolte-bringup.md`): 123 parches aplican con `git apply` simple,
  incluido `0200-herolte-board-target`. 12 movidos a `xnu/patches-pending/`
  (los 10 rotos m?s `0133`/`0134` de GPU del A5, publicados despu?s).
  **El kernel HEROLTE todavía no se compiló**: Actions pendiente.
- `shim/herolte/xnu_boot` (loader) y `tools/mkadt_herolte.py` escritos y
  compilados/ejecutados localmente; sin prueba en el teléfono.
- `0106`/`0107` reescritos como `0201-herolte-amfi-bridge` y
  `0202-herolte-4k-unsigned-dyld-cache`; 125 parches aplican en orden.
- **Primer kernel HEROLTE compilado en Actions** (fork `wardevsa/ios-a5xelte`,
  rama `herolte`, run 39477885586, commit fb6194b): artefacto `xnu-kernel`
  de 61 MB. El chequeo de LSE encontró una sola coincidencia, dentro de
  `K256` (constantes de SHA-256 en `__TEXT`), es decir, datos: el código del
  kernel no tiene atómicas LSE. El chequeo ahora ignora `K256`.
- Actions publica los errores de compilación como anotaciones públicas
  (los logs requieren sesión de GitHub).
- **Primer arranque de XNU en el S7** (`xnu-boot.img`: loader + payload
  pegado de 16.474.720 bytes; kernel sha256 `61a9dd49…ca5d`, cmdline
  `debug=0xc serial=3 cpus=1 keepsyms=1 -enable_kprintf_spam -noprogress`).
  Foto del usuario: consola de XNU en el framebuffer con VM bootstrap,
  zone_init, firehose, scheduler, KDP serial, `iBoot version: herolte-entry`,
  `SWEET PRNG`, `A5XELTE pthread: libpthread-514.100.2 registered`,
  `SWEET AMFI: built-in interface registered`, platform expert iniciado.
  Pánico en `SweetCPU.cpp:86`: `unsupported topology cpu=0 mpidr=0x100
  count=1` (el chequeo esperaba MPIDR 0 del A5).
- `0203-herolte-boot-mpidr`: el MPIDR de arranque es constante de placa
  (`A5XELTE_BOOT_MPIDR`: A5 `0x0`, herolte `0x100`).
- **Kernel completo hasta la espera del root** (run 39481021599, kernel
  sha256 `ffa3d8ea…432f`, misma cmdline). Foto del usuario: `A5XELTE CPU:
  cpu=0 mpidr=0x100 came alive; SGI1 OK`, `1/1 CPUs initialized, SGI1
  verified`, BSD init, AppleKeyStore, IOWatchdog, IOCoreSurfaceRoot, HID de
  botones/touch, SWEET AMFI (0201) y Sandbox registrados, HFS 627.100.6,
  self-tests de Skywalk `PASSED`, `lo0`/`gif0`/`stf0`, y finalmente
  `Waiting on <dict>IOProviderClass IOMedia, Content Apple_HFS</dict>`.
  Es el punto esperado: no hay driver de almacenamiento todavía.
- **Primer probe UFS** (`0204`, run 39484347438, kernel `d3905386…45f2`,
  `ufsprobe=1`): `cap 0x383ff0f ver 0x200 hcs 0x10f hce 0x1 is 0
  utrlba 0x0:ef002000 dbr 0 rsr 1`, `txprdt 0xc rxprdt 0xc nexus 0xffff`.
  El host quedó vivo tras S-Boot y tomó nuestra lista. TEST UNIT READY en
  LUN 0 (3 veces): `ocs 0x7 upiu 0x21 response 0x1 status 0x2`, o sea un
  UPIU de respuesta real con CHECK CONDITION: el transporte (UTRD con
  offsets en bytes, PRDT, NEXUS, doorbell) funciona. El probe no siguió a
  READ porque abortaba tras el TUR. Siguiente: imprimir el sense, probar
  LUN 0..7 y leer LBA1 aunque falle el TUR.
- **Segundo probe UFS** (run 39486812960, kernel `00f0b0da…deb1`): LUN 0–3
  responden NOT READY (sense key 2, ASC/ASCQ 0/0); LUN 4–7 ILLEGAL REQUEST
  ASC 0x25 (no existen: el S7 tiene 4 LU). READ(10) LBA1 en LUN 0: NOT
  READY. Hipótesis: S-Boot deja el dispositivo en un modo de bajo consumo;
  Linux lo reactiva con START STOP UNIT (ACTIVE) al W-LUN UFS Device
  (`0xD0`). `0204` ahora lo hace antes del primer comando (probe e init).
- **Tercer probe UFS: lectura funcionando** (run 39489906319, kernel
  `869c4c5f…d74a`). W-LUN `0xD0` TUR: NOT READY ASC/ASCQ 04/02
  ("initializing command required"); `START STOP UNIT (ACTIVE) 0`; LUN 0–3
  TEST UNIT READY 0; `READ(10) LBA1 0, signature EFI PART`; GPT de 128
  entradas de 128 bytes en LBA 2; particiones p1 `BOTA0` … p17 `USERDATA`
  (~21,5 GB, bloques de 4 KiB). Primera lectura del UFS desde XNU.
- **Primer root montado desde UFS.** Volumen HFSX de 32 MiB
  (`hfs-test-image`, sha256 `043f1459…8b94`) escrito por adb/TWRP al inicio
  de USERDATA (`/dev/block/sda18`); BOOT con `rd=ufsroot0 ufsroot=USERDATA
  cs_enforcement_disable=1` (mismo kernel `869c4c5f…`); ambos verificados por
  readback. Foto: `"USERDATA" on LUN 0: first block 0x22e0ac, 21566 MiB,
  read-only`, `BSD root: ufsroot0, major 1, minor 0`, `hfs: mounted HEROTEST
  on device b(1, 0)`, `root volume is not authenticated (error 25);
  continuing unsealed`, `devfs_kernel_mount: kernel_mount failed: 2` (la
  imagen no tiene `/dev`), y pánico esperado `exec of /sbin/launchd failed,
  errno 2`. Siguiente: imagen raíz de iOS 16.
- **Root de iOS 16.7.16 (iPhone X, D22AP) en USERDATA.** Workflow `ios-root`
  en el repo privado `wardevsa/ios-herolte-root` (la imagen es software de
  Apple; no se publica): HFSX de 20480 MiB, 3 partes gzip verificadas por
  SHA-256. Escrita con `tools/herolte-flash-root.py` (bloques de 64 MiB con
  readback SHA-256, ceros escritos en el teléfono; un corte del servidor adb
  se retomó con el archivo de estado): 320/320 bloques, imagen sha256
  `2e200c51…13ca8`, firma `HX` en el offset 1024. ADT con `/product` real de
  D22AP (63 propiedades) y kernel `d706ccd8…e271` (incluye 0205). Boot:
  `rd=ufsroot0 ufsroot=USERDATA ufsrw=1 rootrw=1 cs_enforcement_disable=1
  unentitled_ios_sim_launch=1 ignition_level=1 launchd_unsecure_cache=1
  wdt=-1 -wdt_no_pmu wdt_test=no_user_checkin`, verificado por readback.
- **Primer arranque de iOS** (log persistente 0206, kernel `012d056a…af10`,
  53 flushes): launchd hace todo el early boot (fsck, mount-phase-1/2,
  keybag, obliteration, launchd_cache_loader con `launchd_unsecure_cache`) y
  llega a `Early boot complete`; lanza SpringBoard, backboardd, keybagd,
  bluetoothd, fairplayd.H2, etc. SpringBoard aborta en loop (24 veces):
  `NSInternalInconsistencyException: We expect a valid bounds for
  configuration ... Main-External ... CADisplay.name = Wireless ... bounds
  {{0,0},{0,0}}` — no había display principal: el `disp0` del ADT decía
  `samsung,herolte-display` y AppleCLCD matchea `samsung,a5xelte-display`.
- **Con el ADT corregido** (boot `67953d9b…ea19`, mismo kernel): `SWEET FB:
  AppleCLCD 1440x2560 stride 5760 at 0xe2a00000 ... presented as 1125x2436`,
  backboardd configura el display (`display on`) y crea superficies
  1440x2560 y 1125x2436; **SpringBoard ya no crashea** (solo CommCenter, sin
  módem, y driverkitd). En ~5 min de log todavía no hay ningún `swap`.
- **Arranque largo (~20 min) con el ADT corregido:** log hasta el flush #37
  (46 KB). backboardd hace `SwapBegin` (sel 4) y sel 52, pero nunca
  `SwapEnd` (sel 5): ningún `SWEET FB: swap`, ninguna registración de
  notificaciones de vsync. El log deja de crecer bastante antes del final.
  `0207`: sampler de hilos (`sweet_sample.c`, SpringBoard/backboardd, a los
  90 s y cada 120 s) y latido `HEROLTE LOG: alive N s` cada 60 s.
- **Muestreos 0207** (kernel con sampler, ~14 min, latido estable cada
  60 s: el sistema no está colgado). Simbolizado contra la dyld cache de la
  imagen: el hilo `IOMFBServer` de backboardd rasteriza con el renderer de
  CPU de QuartzCore (`CA::OGL::SW::scanline`, `vAlpha_Blend` de vImage) y
  reintenta `eagl_init` (busca GPU) en cada `render_for_time`; el hilo
  principal de backboardd queda en `CA::Display::Display::update` (mach_msg)
  y SpringBoard espera en `FBSystemShellInitialize` (check-in síncrono con
  backboardd). Con un solo A53 el primer frame no termina.
- `0208`: SMP en los 4 A53 (MPIDR `0x100..0x103`) por PSCI `CPU_ON`, IPIs
  GICv2 dirigidas por la máscara de ITARGETSR0 de cada núcleo (adaptado de
  los pendientes 0112/0113 del A5). Requiere `cpus=4`.
- **Primer arranque con 4 núcleos** (`cpus=4`, boot `77af8df8…d298`):
  foto `A5XELTE CPU: cpu=1..3 PSCI CPU_ON rc=0 ... came alive; SGI1 OK`,
  `4/4 CPUs initialized, SGI1 verified`; el arranque va notablemente más
  rápido. Log (flush #67, 11 min): el hilo principal de backboardd ya no se
  bloquea; ahora espera en `DMPerformMigration` (XPC síncrono) mientras
  `com.apple.migrationpluginwrapper` aborta (3 veces), y SpringBoard sigue en
  `FBSystemShellInitialize`. CommCenter crashea 45 veces (sin módem). Sin
  `swap` todavía.
- `tools/herolte-tune-ios-root.sh` (en el workflow `ios-root`): como las
  imágenes v12/v13 del donor, `LastSystemVersion` en
  `com.apple.migration.plist`, CommCenter fuera de `launchd.plist`,
  `BKNoWatchdogs` + excepción de watchdog para Setup y el esqueleto
  `/private/var/containers`. `herolte-flash-root.py --diff` reescribe solo
  los bloques de 64 MiB que cambiaron.
- **Root ajustado** (22 bloques reescritos con `--diff`, imagen
  `6e77614c…c156`): sin migración ni CommCenter. **Primer SwapEnd de
  backboardd** (`sel 5`, registro de 1132 bytes), seguido de inmediato por
  `display off` (el driver hace el fundido a negro y no presenta), luego
  `display on`; SpringBoard crea sus primeras IOSurfaces (ids 7–10). Muestreo
  a los ~6 min: SpringBoard en `GSEventRunModal` (UI arrancada), backboardd
  rasterizando en 4 hilos (`CA::OGL::SW::image_sampler`). Siguiente BOOT
  (`a3bce0c3…0758`): `a5fb_keep_on=1 a5fb_noconsole=1 a5fb_perf=1`.
- **0209 (volcado de registros de swap):** los dos primeros swaps son
  frames negros a propósito (`0x104=0x80000007`, todos los ids de superficie
  0, fondo `0x10c=0xff000000`); después no llega ningún swap con contenido.
  backboardd crea sus superficies de render como `0x62336138` ('b3a8', 2
  planos) de 1440x2560 y 1125x2436: la superficie por defecto (panel
  1440x2560) contradice el tamaño presentado (1125x2436).
- **🍎 iOS en pantalla (2026-10-22, boot `a2d97ebe…2239`, `sweetfb_native=1`):**
  con el tamaño real del panel, primero el logo de Apple y después la
  pantalla de configuración "Hola" (bonjour), con hora, batería e indicador
  de inicio de iPhone X. Táctil y botones sin driver todavía.
- `0210`: botones por GPIO ALIVE (`0x10580000`, del DTB del BOOT): Power
  GPA2 pin 4; Vol+/Vol-/Home GPA0 pines 3/4/5, activos en bajo, solo lectura
  con antirrebote (driver del A5 parametrizado). Táctil: `sec_ts` en 0x48 de
  HSI2C `0x14E10000`, IRQ GPA1 pin 0 (pendiente).
- **Botones en el teléfono (boot `8c9c5843…dd25`, 0210):** los cuatro se
  detectan y llegan a iOS (`SWEET HID: key 0xe9/0xea/0x40/0x30`). Power
  bloquea/desbloquea (con `a5fb_keep_on` la imagen queda congelada y al
  despertar vuelve "Hola"); Home y volumen no cambian nada en "Hola"
  (identidad iPhone X: se pasa deslizando hacia arriba).
- `0211`: driver táctil `bsd/dev/herolte_touch.c` (sec_ts en 0x48 de
  HSI2C `0x14E10000`, pines GPF1-0/1 función 2, INT GPA1-0 por sondeo cada
  5 ms; eventos `0x71` de 8 bytes, coordenadas 0..4095 escaladas a
  1440x2560) y `SweetHID` con la geometría del panel del S7. No toca las
  LDO32/33 del PMIC: si no responde, lo deja anotado.
- **0211 en el teléfono:** GPF1 `dat=0` y GPA1 `dat=0` (SDA/SCL e INT en
  bajo), el HSI2C táctil queda en `trans=0x2000c` con el primer byte en la
  FIFO: el sec_ts está sin alimentación después de S-Boot.
- **0212 en el teléfono:** el batcher del PMIC (`0x10550000`) completa el
  envío del registro, pero la lectura queda en `bat_state=0x200` con la FIFO
  RX vacía; no se encendió nada (la verificación de voltaje no llegó a
  correr). `0213`: init del bus como el probe de Linux (reset, master, código
  HS `0x0f`, HS|AUTO), tres formas de lectura (ext de Linux, 7 bits, con STOP)
  y volcado de registros en cada falla.
- **0213/0214:** ambos congelaron el teléfono (0213 tras resetear el HSI2C
  del PMIC; 0214 al arrancar el primer programa del batcher a ~56 s).
- **0215 (sondeo de solo lectura, arrancó bien):** PMU APM
  `config=0x1 status=0x10000 option=0` (M3 alimentado pero retenido, sin
  `ENABLE_APM`), mailbox `0x11240000` todo en 0, SRAM `0x11200000` con una
  tabla de vectores Cortex-M válida (`00004000 0000009d …`): S-Boot deja el
  firmware del APM cargado y el M3 detenido.
- `0216`: alimentación del táctil por el APM, como Linux con la pantalla
  encendida: liberar el M3 (`APM_CONFIG |= 1`, IRQ del mailbox a 0,
  `APM_OPTION |= ENABLE_APM`) y pedirle por mailbox lecturas/escrituras del
  S2MPS16 (LDO32/33). El batcher queda tras `herotouch=2`.
- **🖐 Táctil funcionando (0216, boot `626b33c7…2d1d`):** el APM responde
  por mailbox (S2MPS16 `id=0x2`, `L32CTRL=0x2e`, `L33CTRL=0x3c`;
  escrituras `0xee`/`0xfc` con respuesta `0xa`, readback correcto); con las
  LDO encendidas SDA/SCL suben (`GPF1 dat=0x3`), el sec_ts está en modo app
  (`0x20`, id `ac a5 52`, tx=15 rx=26) y los toques llegan a iOS
  (coordenadas 0..4095 confirmadas). Muy lento y el gesto de deslizar hacia
  arriba no se completa: lecturas I2C con `int=0x400` (NACK) justo después
  de apoyar el dedo pierden los eventos de movimiento.
- `0217`: reintentos de lectura como `sec_ts_i2c_read()` (hasta 10),
  contadores `moves/i2c_retries/lost_reads`; las pausas de 11 s solo con
  `herotouchslow=1` (el táctil queda listo a los pocos segundos).
- **0217 en el teléfono:** `moves=835 i2c_retries=6 lost_reads=0`: los
  movimientos llegan completos; el gesto en "Hola" no avanza porque Setup
  espera CoreTelephony/activación (igual que el donor).
- **🏠 Pantalla de inicio de iOS (2026-10-23):** imagen con Setup marcado
  como completo (imagen `035edb65…d60a`, flasheo diferencial de 155
  bloques): pantalla de inicio y Centro de control con el táctil. Sin apps
  (el staging excluía `/Applications`; dos iconos "Waiting…") y muy lento.
- `STAGE_ALL_APPS=1` en `ios-root` (todas las apps, ~215 MiB) y `0218` +
  ADT `cpu4..7`: los 4 Mongoose (MPIDR `0x0..0x3`) como lógicos 4–7 con
  `cpus=8`.
- **8 núcleos (ADT con `arm,cortex-a53` también en los Mongoose):**
  `8/8 CPUs initialized`; `0219` confirma contador común a los dos clusters
  (lag < 1 ms) y temporizadores que despiertan en los 8 (21 ms sobre 20).
  Los Mongoose reportan `midr=0x531f0011`, `ctr=0x84448005` (línea de
  I-cache de 128 B frente a 64 B en los A53).
- Con todas las apps se quedaba en el logo: `lsd` no terminaba de sembrar la
  base de LaunchServices porque MobileGestalt calculaba el UDID y esperaba
  para siempre `mac-address-bluetooth0` (no estaba en `/chosen`). Con MACs
  sintéticas en el ADT (`02:48:45:52:4f:0x`): **pantalla de inicio con
  iconos** (Fotos, App Store, Ajustes, Teléfono, Safari, Mensajes) y
  Ajustes > Información abre ("iPhone X", iOS 16.7.16, 21 GB).
- **Batería (0220/0221):** el fuel gauge es el del MAX77854 (`0x36` en
  HSI2C_1 `0x13650000`, pines GPD1-2/3; en HSI2C_0 no hay ACK). Lecturas
  reales en el teléfono: 100 %, 4339 mV, +114 mA con cargador; 4043 mV,
  −749 mA sin él; FULLCAP ≈ 2000 mAh. iOS muestra 100 % → 99 %.
- **Botón de encendido (0220):** con `a5fb_keep_on` se acepta el apagado de
  pantalla si llega < 3 s después de pulsar Power; bloquea y apaga la
  pantalla, y vuelve con la pantalla de bloqueo.
- `0222`: `sweetfb_scale=1` experimental, iOS dibuja 960x1706 y el kernel
  escala x1.5 (menos píxeles para el renderizado por CPU).
- **Más RAM (2026-10-23):** el segundo banco de DRAM (`0x880000000`,
  2 GiB, sin `reserved-memory`) para XNU con `mkadt_herolte.py --bank2`.
  Con 2 GiB el kernel ve la memoria pero entra en pánico en
  `kmem_range_init` (no entran sus rangos virtuales). Con
  `--bank2-mb 1024` arranca; los secundarios no llegaban (CPU_ON rc=0 con
  entrada > 4 GiB) y `0223` entra por un trampolín en `0x8fffe000`:
  **1 GiB y 8/8 núcleos**, pantalla de inicio "bastante más fluida, abre
  todo mucho más rápido".
- **0224:** copia a pantalla en paralelo (3 hilos ayudantes): de 10–20 ms a
  ~5 ms por cuadro, hasta 16 fps con movimiento. El log de `kmem` mostró
  por qué 2 GiB no entraba: el kernel (configuración macOS) reserva un
  compresor de 16 × RAM; `vm_compression_limit` lo limita. Con 2 GiB pasa
  ese punto pero entra en pánico en `write_pte_fast` (PTE no alineada,
  páginas de 16 KiB sobre 4 KiB). **Configuración actual: `--bank2
  --bank2-mb 1536`, `vm_compression_limit=98304`, `cpus=8`: 1.5 GiB,
  arranca.**
- **GPU Mali-T880 (0225/0226):** el dominio G3D y los relojes ya vienen
  encendidos de S-Boot; `GPU_ID=0x08802000` (Mali-T880 r2p0), 12 shader
  cores (`0xff0f`), 1 tiler, 1 L2. Con `herogpu=3`: L2, shader core 0 y
  tiler encendidos (ready `0x1`) y **primer trabajo en la GPU**:
  `WRITE_VALUE` en JS1/AS0 con `irq=0x2 mmu=0 exception=1 output=0`, sin
  fallos y sin afectar a iOS.
- **🎨 La GPU dibuja (0227–0230, 2026-10-24):** el descriptor simple de la
  T720 (SFBD) da `DATA_INVALID_FAULT`; con el multi-target de Mesa v5
  (MFBD) y el tiler "desactivado con jerarquía" (máscara 4096, cabecera de
  512 bytes) el fragment job escribe **256/256 píxeles** en memoria
  privada, y con `herogpu=6` **pinta toda la pantalla 1440x2560 de verde
  en 16.6 ms con un solo shader core** (foto del usuario). La copia de iOS
  se pausa 8 s (`sweet_fb_hold_until`) para que se vea.
- **0231:** los **12 shader cores** (`0xff0f`) encienden con la tensión de
  S-Boot y pintan la pantalla entera en **3.26 ms** (5× más que un núcleo),
  estable. `COHERENCY_FEATURES=0`: la GPU no ve las cachés de la CPU, así
  que leer una superficie de iOS exige limpiarla antes (3.8 ms, un núcleo).
  La copia por "preload" del render target da `DATA_INVALID_FAULT`; Mesa
  no usa preload en Midgard (copia con un fragment shader). Copiar con la
  GPU frames dibujados por la CPU no compensa: la aceleración real pasa
  por shaders (primero un triángulo) y, a la larga, por traducir lo que
  pide CoreAnimation/Metal.
- **0232/0233: primer dibujo 3D, un triángulo con shader** (foto del
  usuario). Un tiler job (JS1) guarda el triángulo en la lista de
  polígonos (cabecera 32 palabras, cuerpo 48) y un fragment job (JS0)
  limpia la pantalla y ejecuta un shader Midgard de un bundle, ensamblado
  a mano (`tools/herolte-midgard-shader.py`). Todo en 16 ms. En 0232 no
  se veía nada porque el alpha test fijo de Midgard quedó en NEVER; con
  ALWAYS (0233) el triángulo aparece. Sale casi negro (`02020202`): el
  shader escribe r0 como fp32, y las constantes fp16 1.0 se leen como
  ~0.008. Siguiente: texturas → escalado por GPU (iOS a 720p).
- **0234: primera textura, escalado por GPU** (`herogpu=9`, foto del
  usuario). Una imagen de 180x320 se dibuja como un quad de pantalla
  completa con filtro bilineal: la GPU la agranda 8x a 1440x2560. Sin
  vertex shader, como el preload de Mesa: un varying con coordenadas de
  texel sin normalizar. Shader de 4 bundles ensamblado a mano (ld_vary,
  imov a r28, textura, writeout). Los píxeles leídos coinciden con sus
  texels, y en el borde de un cuadro sale la mezcla del filtro.
  **3.26 ms con los 12 cores** (34 ms con uno). Siguiente: que iOS
  dibuje a 720x1280 y la GPU escale cada frame a la pantalla.
- **0235: iOS en pantalla a través de la GPU** (`sweetfb_scale=1
  sweetfb_gpu=1`). Cada frame de iOS es la textura del quad de 0234:
  ~4.4 ms por frame con la limpieza de caché, sin fallos. Más fluido, pero
  el cuello de botella es CoreAnimation dibujando en la CPU (3-11 fps según
  la pantalla). 960x1706 son 320 puntos @3x, más angosto que cualquier
  iPhone de iOS 16: la interfaz se rompe. 1125x2001 (0236) tampoco sirve:
  UIKit elige la barra de estado por ancho en píxeles y notch.
- **0237:** como syncmodz/ios-s9, el ADT describe un iPhone XR entero
  (`--scale2`: 828x1792 @2x, subtype 1792). La GPU lo dibuja a alto
  completo con barras negras a los lados; el touch se normaliza sobre esa
  franja. Pendiente de probar.
- **0238 (de ios-s9):** los hilos de UI y render van a los Mongoose
  (cpus 4-7) en vez de los A53, y AppleKeyStore responde wrap/unwrap
  (securityd reintentaba sin fin y cada llamada iba al log). Probado:
  más fluido, log de AKS de 1600 a 19 líneas. El XR deja barras negras y
  el Centro de Control sin blur (fondo negro: el blur es de Metal).
- **0239: HeroGPU, etapa 1 de la aceleración completa.** Servicio IOKit
  para que procesos de iOS usen la Mali (GetParam con los números de
  Panfrost, CreateBO/FreeBO/MapBO, Submit). Selftest en el teléfono:
  `GPU_ID 0x880 rev 0x2000 shaders 0xff0f`, un WRITE_VALUE desde un buffer
  de usuario en VA 0x40000000 → **OK en 115 µs**. Siguiente: Mesa Panfrost
  compilado para iOS con un libdrm sobre HeroGPU (como Bergamota con
  freedreno), luego la capa Metal de Chlorophyll.
- **0240-0242: programas de iOS en la GPU.** Zona de "drop" en USERDATA
  (`tools/herolte-drop.py` desde TWRP, el kernel la instala en
  `/private/var/herolte/` cuando la raíz pasa a lectura-escritura; launchd
  corre `autorun`). 0242 corrige `pmap_sync_page_attributes_phys`, que
  truncaba direcciones físicas sobre 4 GiB (panic en MapBO). Probado con
  `herogpu-test` desde iOS: los parámetros de Panfrost, WRITE_VALUE → OK en
  358 µs y un FRAGMENT clear de 64x64 → **4096/4096 píxeles OK en 197 µs**.
- **Etapa 2 (`gpu/mesa`, workflow `mesa-ios`):** Mesa 25.0.7 Panfrost
  (Gallium + compilador Midgard) dentro de OSMesa, compilado para iOS, con
  un libdrm que traduce los ioctl de Panfrost a HeroGPU. `osmesa-test`
  dibuja un triángulo con OpenGL y mide fps; resultado en el log del kernel.
- **Primer OpenGL en la Mali desde iOS.** `GL_RENDERER = Mali-T880
  (Panfrost)`, GL 2.1. Hicieron falta dos arreglos: 0243 configura la GPU
  como Linux para un T880 r2p0 (`SHADER_CONFIG.LS_ALLOW_ATTR_TYPES`,
  clock gate del tiler, throttle del JM), y el libdrm devuelve a Mesa el
  tamaño real del heap del tiler (32 MiB, no los 128 pedidos: el tiler
  escribía sobre otros buffers → DATA_INVALID_FAULT 0x58). Resultado: sin
  fallos, centro rojo `0xff0000ff`, fondo azul, 8192 píxeles del triángulo
  exactos; **256x256 a 159 fps** con `glFinish` en cada frame. Siguiente:
  la capa Metal de Chlorophyll sobre este Panfrost, para CoreAnimation.
- `sweetfb_scale=1` (0222) muestra la imagen rayada y duplicada (las
  superficies a 960x1706 tienen otro formato): queda desactivado.
- Pendiente: nodo `/product` del ADT a partir del IPSW; root (UFS).

## 2026-10-25 — hero2lte (Galaxy S7 Edge SM-G935K, Exynos 8890)

- Dispositivo: SM-G935K (`G935KKKU3EVG2`, `hw_rev=8`), TWRP en `RECOVERY`.
  Backups SHA-256 verificados de `BOOT` (`sda5`, 40 MiB), `EFS` (`sda3`,
  20 MiB) y `RECOVERY` (`sda6`, 46 MiB) fuera de git (`backup/hero2lte/`).
- Mapa de hardware verificado en vivo desde `/proc/device-tree`, `/proc/iomem`
  y `dmesg`: idéntico a `herolte` en CPU (4× A53 `0x100..0x103` + 4× Mongoose
  `0x0..0x3`), GIC-400 (`0x11001000`/`0x11002000`), RAM (`0x80000000+0x7e400000`
  y Bank 2 `0x880000000+2G`), framebuffer `0xe2a00000` (`1440x2560`), DECON_F
  `0x13960000`, UFS 2.0 `0x155a0000` (`KLUBG4G1CE-B0B1`, `USERDATA` `sda18` de
  25.228 MiB), GPIO keys en ALIVE `0x10580000` (Power `GPA2-4`, Vol+/Vol−/Home
  `GPA0-3/4/5`), `sec_ts` en `0x48` de `0x14e10000` (`LDO32=1,85V`,
  `LDO33=3,3V` en `s2mps16@66` vía APM `0x11240000`), fuel gauge `max77854` en
  `0x36` de `0x13650000` y Mali-T880 en `0x14ac0000`.
- **Probe etapa 1 en `hero2lte`** (`probe-boot.img`, espejo en `sec_log`
  `0x91a00000` leído desde `/proc/last_kmsg` tras el reinicio automático a
  TWRP): `EL=1`, `SCTLR=0x30c5183e`, `FDT=0x8a000000`, `IMAGE=0x80104000`,
  `MIDR=0x410fd034`, `MPIDR=0x80000100`, `MMFR0=0x1122` (`16K PAGES: NO`),
  `PFR0=0x2222`, `ISAR0=0x11120`, `CNTFRQ=0`, `TRIG=0x12b0`, `INITRD`
  `0x89000000..0x890dbf7f`.
- **Primer arranque de XNU + UFS + PID 1 en `hero2lte`** (`herolog-1.txt`,
  flush #4, 14.013 bytes): 1,5 GiB Bank 2 (`0x880000000`), `8/8 CPUs
  initialized, SGI1 verified` (temporizadores ~21 ms en los 8 núcleos),
  `SWEET BATTERY: 14% 3381mV -632mA rem=475mAh full=3436mAh`, GPIO keys
  detectados (`key=0`, `key=2`), UFS LUN 0–3 listos + GPT de 18 particiones
  (`p18 USERDATA 1348252+6458468 (25228 MiB)`), `hfs: mounted HEROTEST on
  device b(1, 0)`, `*** SWEET userspace: init running as PID 1 ***`, y
  Mali-T880 (`GPU_ID=0x8802000`, `shader=0xff0f`).
- **Hallazgo APM SRAM tras reset duro de PMIC:** tras un reset de 7 s
  (`MRSTB`), la SRAM del APM (`0x11200000`) pierde el firmware que carga Linux
  (`SRAM 35cac56b 60985ce0…` en vez de `00004000 0000009d…`). `xnu_boot.c`
  ahora recarga los 12.136 bytes del firmware Cortex-M3 en `0x11200000` si no
  está presente, y si `Vol+` (`GPA0-3`) está pulsado al arrancar pide TWRP.
- **0239 compilado en Actions y probado en `hero2lte` (run `40194847651` en
  `biennvops/ios-a5xelte`, kernel `104d70f4…63f9`, `xnu-boot.img`
  `2eaa33fa…b4a7`):**
  - `xnu_boot.c` conmuta el MUIC `MAX77854` (`0x25` en `HSI2C_1` `0x13650000`,
    `CONTROL1 0x0c = 0x49`) a `USB_AP` tras S-Boot.
  - `bsd/dev/sweet_usb.c` activado en `HEROLTE` (`DWC3 0x15400000`, `USBDRD PHY
    0x15500000`, `PMU +0x704 = 1`): **macOS enumera en vivo `Sweet iOS (USB
    Ethernet)` (`en10`, `idVendor=4617`, `idProduct=1`, `status: active`)**
    mientras corre XNU/iOS 16, con streaming UDP del log a `192.168.7.1:5140`
    y comando remoto UDP `"twrp"` en `:5140` para reiniciar a TWRP desde la Mac.
    En `herolog-ios3.txt` (flush #31, 79.687 bytes): `SWEET USB: ue0 rx 116 tx
    198 frames` intercambiados con macOS.
  - `pmap_create_commpages` alineado a `PAGE_RATIO` (`16 KiB`), `sweetfb_stretch=1`
    (estirado a pantalla completa `1440x2560` sin barras negras en `@2x`), y
    combinación física **`Vol+` + `Home` → TWRP** en `a5xelte_keys.c`
    (confirmada en el teléfono sin palillos).
  - `xnu-boot.img` `6c10073a…c3f7`: kernel `0239` (`104d70f4…63f9`) con
    resolución nativa `1440x2560` `@3x` (`sweetfb_native=1`). `en10` configurado
    en `192.168.7.1/24` sin `sudo` mediante `networksetup -setmanual "Sweet iOS
    (USB Ethernet)" 192.168.7.1 255.255.255.0`: `ping 192.168.7.2` responde con
    0 % de pérdida (`1,53 ms` RTT) y el stream UDP en vivo (`192.168.7.1:5140`)
    entrega en tiempo real los eventos `HEROLTE TOUCH:`, `A5XELTE FB:` y `exec`
    mientras iOS 16 corre en el teléfono.
- **Modo 16:9 `@2x` (`--iphone8` en `mkadt_herolte.py`, `23bdd15d…4c1f`):**
  canvas `750x1334` (`375x667` puntos `@2x`, relación 16:9 exacta sin
  estiramiento ni barras negras, `home-button-type = 0` con botón físico Home
  activo y `artwork-device-subtype = 1334`), escalado a `1440x2560` por los 12
  shader cores de la Mali-T880 (`sweetfb_scale=1 sweetfb_lw=750 sweetfb_lh=1334
  sweetfb_gpu=1`) en **`avg_copy_us=3967` (~3,97 ms/cuadro)** con 3,7× menos
  píxeles para el rasterizador de `backboardd`. Reinicio remoto a TWRP por UDP
  (`"twrp"` → `192.168.7.2:5140`) verificado sin tocar el teléfono.
- **Causa raíz del Dock/Widgets blancos y pérdida de blur al terminar la
  animación (`artwork-display-gamut = "sRGB"` en `mkadt_herolte.py`,
  `25027469…6458`):** `d22ap.adt` declaraba `artwork-display-gamut = "P3"`, lo
  que hacía que `SpringBoard` y `backboardd` creasen las superficies en caché
  del Dock (`1368x294`), fondo de pantalla y App Switcher (`1440x2560`,
  `1007x1792`) en formatos P3 de 10 bits (`0x62336138` `'b3a8'` de 2 planos y
  `0x77333072` `'w30r'`), que el rasterizador por software `CA::OGL::SW` no
  soporta. Con `artwork-display-gamut = "sRGB"`, `SWEET SURF:` confirma que
  todas esas superficies (`id 9..13, 16`) se crean como `0x42475241` (`'BGRA'`,
  `planes 0`).
- **0239 actualizado (run `40201034349`, kernel `98962a00…d649`, `xnu-boot.img`
  `dd40910c…0e6b`):** `SweetSurface.cpp` rechaza con `kIOReturnUnsupported` los
  formatos hardware YUV/JPEG/10 bits (`0x34323066` `'420f'`, `0x4a504547`
  `'JPEG'`, `0x62336138` `'b3a8'`, `0x77333072` `'w30r'`) para que `SpringBoard`
  conserve las superficies `'BGRA'` (`0x42475241`) al finalizar las animaciones
  del App Switcher en vez de sustituirlas por buffers `'420f'` vacíos (grises).
  Además, `sweet_usb.c` y `SweetHID.cpp` aceptan `"type <texto>"` por UDP en
  `192.168.7.2:5140` para inyectar pulsaciones de teclado USB HID desde la Mac.
- **Causa de los pánicos intermitentes en reinicios en caliente (`xnu_boot.c`):**
  S-Boot entra a `xnu_boot` con MMU y D-cache apagadas (`SCTLR=0x30c5183e`), de
  modo que `copy_bytes`/`zero_bytes` escriben directo a DRAM; hacer solo
  `dc cvac` sin invalidar antes dejaba líneas sucias/viejas en L2 (de TWRP o del
  arranque previo) sobre `0x8fffe000` (trampolín SMP) y sobre las tablas de
  páginas de bootstrap encima de `topOfKernelData`. `xnu_boot.c` ahora ejecuta
  `dc ivac` sobre `0x8fffe000` y los primeros 64 MiB de la ventana de RAM antes
  de copiar, y `dc civac` + `ic iallu` al terminar.
- **🍎 iOS 16.7.16 arrancado en `hero2lte` (SM-G935K, `xnu-boot.img`
  `b20ed162…145d`, root `72031acb…b86e7`, `herolog-ios1.txt` flush #72,
  112.713 bytes, `alive 720 s`):** 20 GiB HFSX en `USERDATA` (320/320 bloques
  verificados); APM SRAM cargada por `xnu_boot.c` (`00004000 0000009d…`,
  `S2MPS16 id=0x2 L32CTRL=0x2e->0xee L33CTRL=0x3c->0xfc`), `sec_ts`
  (`id ac a5 52`, `tx=15 rx=27`, `moves=1539 i2c_retries=6 lost_reads=0`,
  multitouch 0..2); batería `25% 3836mV +191mA rem=863mAh full=3484mAh
  charging=1`; Mali-T880 presentando cuadros en `avg_copy_us=4462` (hasta
  9,2 fps).
- **Prueba a resolución nativa `1440x2560` `@3x` (`f45b402a…31d5`,
  `sweetfb_native=1`):** pánico diagnóstico `0226` en pantalla (foto del
  usuario, OCR): `HEROLTE: unaligned pmap_enter va=0xfffe37000
  pte_p=0xfffffff824eb31b8 pte=0x4200088032acec3 kernel=0 bt
  0xfffffff00740c68c ... 0xfffffff007414af8 0xfffffff007439be0
  0xfffffff0073d5a7c 0xfffffff007aa8160 @pmap.c:5609`. Simbolizado contra
  `kernel.development.herolte`: `_pmap_enter_pte` ←
  `_pmap_enter_options_internal` ← **`_pmap_create_commpages + 0x1e8`** ←
  `_commpage_populate` ← `_vm_commpage_init` ← `_zone_init`.
- **Causa raíz de `unaligned pmap_enter` (el 75 % de los arranques):** en
  `_pmap_create_commpages`, XNU elige la dirección aleatoria de
  `commpage_text64` desplazando `random()` 12 bits (`4 KiB`, `0xfffe00000 |
  (rand << 12)`), pero `commpage_pmap` usa páginas lógicas de `16 KiB`
  (`write_pte_fast` exige `pte_p` alineado a 32 bytes, es decir `(rand & 3) ==
  0`). En 3 de cada 4 arranques `(rand & 3) != 0` y entra en pánico en
  `pmap_enter_pte`. Con `rand & 0xfc` en `_pmap_create_commpages` (`60978314…19c0`),
  `commpage_text64` queda siempre alineado a 16 KiB y **arranca a la primera en
  `1440x2560` `@3x` nativo (`sweetfb_native=1`)** a pantalla completa, con el
  desenfoque del Centro de control funcionando.
## 2026-10-31: aceleración por GPU usable

- Resolución interna de iPhone 8 (750x1334 @2x, `mkadt_herolte.py --iphone8`), escalada por la GPU al panel. La fluidez mejora mucho.
- Boot args: `sweetfb_native=1 sweetfb_scale=1 sweetfb_lw=750 sweetfb_lh=1334 sweetfb_gpu=1 herogpu_mhz=650 herocpu_mhz=2600 herosb=1`.
- Medido: Mongoose 2598 MHz a 1075 mV, GPU 650 MHz. En reposo 7-22 % de 800 % de CPU.
- `hero-run` mueve `BTAudioHALPlugin` fuera de `HAL/`: `launchd` y `mediaserverd` dejan de gastar CPU. La pista es de ios-s9.
- Fondo: imagen fija desde SpringBoard (`herosb.c`, `herosb=1`). No hay proveedores de PosterBoard, la galería sigue vacía.
- Lista de servicios desactivados: `tools/herolte-disabled.list`, copiada como `disabled.list` a la zona de drop. Con 41 servicios SpringBoard no dibujaba: algún servicio de los otros 13 es necesario, sin identificar.
- Gestos: con `home-button-type` 2 aparece la barra roja. Con 1 no hay barra, pero tampoco gestos. Forzar `_UIStatusBarVisualProvider_Phone` en SpringBoard lo hace cerrarse; `gestures.off` en la zona de drop deja esos ganchos apagados.
- `JOB_READ_FAULT` (0x42): tras él ni un trabajo en memoria del kernel corre; no lo curan hard reset ni apagar el dominio G3D. No se vio desde el cambio de resolución, en pocas pruebas. Causa desconocida.
- Falta: límite térmico, audio, Wi-Fi.
## Pantalla a 60 Hz reales (0296-0297)

El bootloader deja el vclk de DECON_F en el oscilador de 26 MHz (`MUX_DISP_PLL`, CMU_DISP0 +0x200, bit 12 en 0): 363 ciclos por línea, 35,8 ms por cuadro, un TE de cada tres, 20 Hz, aunque iOS dibujara 40-50 fps. Con el vclk en DISP_PLL (62,5 MHz): 14,88 ms por cuadro, período 16,74 ms (59,7 Hz), medido con el contador de líneas (DECON +0x8c). Sin relación: eclk, relojes de bus, MULTI_PKT_CNT. Los cortes horizontales siguen: un solo cuadro en memoria, reescrito mientras DECON lo lee.

## Sonido en iOS (0300-0303)

El I2S está en reset hasta `CON_RSTCLR` (+0x00 bit 31); sin eso una escritura traba un núcleo. MOD: OPCLK de PCLK, CDCLK de entrada, esclavo. `heroaudio=3`: `/dev/hakios-audio` antes de que arranque mediaserverd y el plug-in AudioServerPlugIn de HakiOS (`gpu/hakios-audio`, MIT) en `/System/Library/Audio/Plug-Ins/HAL/HakiosAudio.driver`. El kernel alimenta el FIFO a mano, por tiempo. Probado: tono de llamada y teclado por el parlante, barra de volumen.

- **Extensiones, GPU y Wi-Fi (2026-11-01):** el kernel ahora responde la consulta `0x60` de AMFI (idea del kernel del JM21): iOS pasa de 1 a 516 plug-ins y aparecen widgets y fondos. El cuelgue que siguió era un bug propio: la tabla L3 número 176 del pool de usuario caía sobre el nivel 0 de la GPU (`0x8ffc0000`), a unos 350 MB de buffers, y ningún reset lo arreglaba; `0307` le da al pool su bloque en `0x8fc00000`. Wi-Fi: con el orden y los tiempos de Samsung el enlace PCIe sube al primer intento, `14e4:4415`, ChipCommon `0x17094359`. Falta firmware y driver. Pendiente: `CalendarWidgetExtension` usa 2 núcleos unos 7 minutos tras cada arranque y launchd reintenta `AegirPoster`.

## Cargador MAX77854 (0311, en curso)

- iOS nunca cargó: sin driver, la ruta CHG del PMIC queda apagada y el teléfono
  descarga aunque esté el cable (−300 mA medidos con USB conectado). TWRP sí carga
  (el bootloader deja la ruta andando); la celda está bien.
- El cargador es el dispositivo i2c 0x69 en el mismo HSI2C_1 que el medidor (0x36);
  registros 0xB0..0xC3 (CNFG_00..12, DETAILS_00/01).
- **Bug 1:** escribir un registro con dos `fg_message()` (reg y valor separados)
  NUNCA llega: cada mitad es su propia transacción y el cargador toma la primera
  como comando nulo. La escritura correcta es un `fg_message()` de 2 bytes con
  stop (`reg, value` en la misma transacción AUTO_CONF).
- **Bug 2:** bits de CNFG_00 según el layout max77823: bit0 CHG_EN (0x01), bit1
  BOOST, bit2 BUCK (0x04), bit3 WDTEN (0x08). Los bits 4-5 que usé primero son
  reservados y la escritura quedaba en 0.
- Con ambas correcciones: `CNFG 0xb1 0x1a -> 0x38` y `0xb9 0x6a -> 0x5` verifican,
  y la lectura de CURRENT del medidor es positiva justo tras el init
  (`charging=1` en el arranque, 4307 mV), pero a los 2 minutos vuelve a negativa:
  el cargador arranca y luego se apaga solo. Sospechas: el watchdog (sin kicker),
  la lectura inestable de CNFG_00 (0x2, 0xe1, 0x0 en un mismo arranque) o la
  protección de escritura de CNFG_00 ligada a CNFG_06 (que también lee 0xff).
- Siguiente build: volcado de los 20 registros dos veces para distinguir lecturas
  NAK (todo unos) de valores reales.

## Cargador: estado tras 6 iteraciones (0311, sin resolver)

Probado y no suficiente: escrituras de una transacción (corrección necesaria: las
escrituras en dos transacciones nunca llegaban), bits correctos de CNFG_00 (CHG 0x01,
BUCK 0x04, WDTEN 0x08 según max77823), unlock de CNFG_06 antes de cada escritura,
kick del watchdog (unlock+WDTCLR = 0x0d) en cada poll de batería, re-asertar
CNFG_00=0x05 en cada poll, y 10 reintentos con 10 ms por transacción.

Datos duros: el i2c al 0x69 funciona (b1/b9 verifican dentro de una sesión), el
cargador ARRANCA al init (corriente positiva, 4307 mV, charging=1) y muere a los
~128 s; después las lecturas muestran valores por defecto. Las lecturas de CNFG_00
son inestables (0x2/0xa/0xe1/0x0 en un mismo arranque). b6 y bf leen siempre 0xff
(probablemente solo-escritura). El medidor (0x36, mismo bus) lee bien siempre.

Hipótesis restantes: (a) el watchdog resetea el cargador y su kick no llega a
efectivizarse (quizá el bit WDTCLR no es bit0), (b) el M3/APM o la PMU reconfiguran
el cargador, (c) el cargador requiere la máquina de estados de cable del MUIC
(detección de tipo de cargador por el M3) para mantener la carga. La (c) es la más
verosímil: Samsung mantiene `max77854_change_charge_path()` + MUIC constantemente.

**Conclusión práctica:** cargar en TWRP entre sesiones. El teléfono dura ~3.5 h en
iOS con la batería llena (consumo ~450 mA). El porcentaje de batería y el medidor
funcionan bien desde iOS. El cargador sigue sin cargar desde XNU.

- **Wi-Fi escanea (0308-0311, 2026-11-02):** `bsd/dev/herolte_wifi.c` carga el firmware del teléfono (de VENDOR, en la zona de drop, fuera del repositorio) en la TCM como brcmfmac y lo arranca: RTE 9.96.17 en BCM43596 C0. Colas msgbuf en RAM del host (`0x8f000000`, 1 MB), ioctls por la cola de control: `cur_etheraddr`, `ver`, CLM, `WLC_UP`, `event_msgs` y `escan`; el primer escaneo vio 11 redes en 2,4 y 5 GHz. `0310` agranda el io_map a 64 MB. Falta: asociarse con WPA2, el camino de datos y la interfaz para iOS.
- **WPA2 (0312-0313):** con `sup_wpa=1` el firmware responde -23 (BCME_UNSUPPORTED): el de Samsung no trae supplicant (Android usa wpa_supplicant). En 0312 se asocia y el enlace sube, pero el AP lo echa cada ~5 s con razón 15 (timeout del 4-way handshake), 33 s sin claves. `0313` hace el handshake en el kernel como wpa_supplicant: buffers en el anillo rx, un flow ring hacia el AP, nuestro elemento RSN por `wpaie`, PMK por PBKDF2, PTK, MIC, desenvuelto AES de la GTK y claves por `wsec_key`; después un DHCP DISCOVER a broadcast para probar las dos claves. SHA-1/HMAC/PBKDF2/AES escritos en el archivo (el kernel solo trae SHA-256), verificados en una transcripción a Python contra hashlib e IEEE/RFC 3394, y de nuevo en el teléfono al arrancar.
- **📶 Wi-Fi conectado con WPA2 (0313, run 41519331439, kernel `8c2f42a5…acaf`, log `wifi-0313`):** `crypto check: PBKDF2 ok, AES key unwrap ok`, PMK en 18 ms, `wpaie 0`, flow ring 2 abierto, handshake 1/4→2/4 y 3/4→4/4 (GTK índice 1, 16 bytes), `keys: pairwise 0, group 0`, **`CONNECTED with WPA2 in 1649 ms`** (-46 dBm) y **`DHCP OFFER: 192.168.1.25 from 192.168.1.1`** enviada a broadcast: las dos claves funcionan; 3 de 3 frames enviados. Las BOOT de prueba de Wi-Fi (0310-0313) usaban una línea sin `heroaudio=3` (por eso no había sonido); BOOT diaria `xnu-boot-0313-daily` = línea diaria + `herowifi=1`, sin `herotwrp`. Falta: drenar los anillos siempre (hilo), `en0` y Apple80211 para iOS.
- `0314` (en0 para iOS): las capas de apollo (xnu 0128-0135, de HackiOS, APSL 2.0) para el mismo xnu-8796 e iOS 16.7.16: `sweet_net.c` (en0 con la KPI de interfaces), `sweet_sta.c`, `sweet_apple80211.c` (las peticiones de wifid), `SweetWLAN.cpp` e `IONetworkStack` (`SweetNetworkStack.cpp`, con el sustituto del demonio de IOKit; `herowifiquiet=0` lo quita). `herolte_wifi.c` es el enlace y la estación debajo: hilo de servicio (1-5 ms), escaneos y uniones pedidos por wifid, salida de en0 por una cola, la dirección del ADT (`mac-address-wifi0`) puesta en el firmware con `cur_etheraddr`, `network.txt` como red fija. en0 se crea en `bsdinit_task` antes de launchd.
- **🌐 Internet por Wi-Fi en iOS (0314, run 41525337235, kernel `1bb58e29…4649`, log `wifi-0314`):** en0 hecho antes de launchd, `SweetNetworkStack: opened by configd; busy state 0`, la estación conecta sola a la red fija (1727 ms) y `en0's link (the BCM4359) is up`; configd lee SSID/BSSID/AUTH_TYPE; **`en0 so far 9391 frames sent, 11076 received (15154960 bytes)`**. Safari intenta cargar apple.com (parpadea blanco/negro: dibujo, no red). Sin ícono de Wi-Fi: **wifid no se lanza nunca** (ninguna petición de wifid): su job tiene `_LimitLoadToDeviceTree = ("wlan", "marconi-wifi")` y el ADT no tenía `wlan` (apollo, boot 53). `mkadt_herolte.py` agrega `/arm-io/wlan`; BOOT `xnu-boot-0314-wlan` = la diaria con ese nodo, sin probar todavía.
- **Con wlan (log `wifi-0314w`):** wifid arranca y habla (CARD_CAPABILITIES, POWER, RSSI_BOUNDS, escaneos; ícono de Wi-Fi). Safari parpadea: WebContent se lanza 56 veces y muere con `sig 11, pc 0x0`, `lr` fuera de la dyld cache; simbolizado: `WebCore::Document::resolveStyle` → código del JIT de selectores CSS que salta a 0. Calor: `CalendarWidgetExtension` al 200 % varios minutos y `xpcproxy` relanzando WebContent; el kernel en reposo 5-6 %. La línea de arranque diaria + `herowifi=1` pasaba los 607 caracteres y cortaba `sweetsample=-`.
- `0315`: `mmap(MAP_JIT)` rechazado (`herojit=1` lo permite), como para una app sin dynamic-codesigning; Wi-Fi encendido por defecto (`herowifi=0` lo apaga) y en cuanto está `wifi/fw.bin` (antes 45 s fijos); `CalendarWidgetExtension` no arranca (como `AegirPoster`); `WLC_SET_PM` 2 al conectar; el hilo del chip duerme 20 ms en reposo. BOOT: la línea diaria sin `herowifi=1`.
- **0315 en el teléfono (log `boot-0315`):** Wi-Fi a 1 s de tener los archivos, conecta en 1,6 s. `HEROLTE JIT: com.apple.WebKit asks for JIT memory: refused`: WebContent ya no cae en loop (5 lanzamientos, no 56) y llega a dibujar, pero la página se ve **negra**; 2 de 5 mueren con `sig 5` en `_WebContentServiceInitializer` → JavaScriptCore. Rechazar `CalendarWidgetExtension` fue peor: SpringBoard, widgets de Mapas y Game Center al 150-390 % pidiéndolo (todo 800-1300 %). `0316` lo deja arrancar de nuevo.
- **Negro de Safari y fondos que faltan: caché de la CPU.** En `hakios-gl` (eagl.c) una imagen "compartida" (la textura es la memoria del IOSurface) que otro proceso dibuja con la CPU nunca se sincronizaba: `my_glBindTexture` y el bucle de inicio de cuadro saltan las compartidas ("una GPU que tiene la memoria muestra lo que hay"), y la Mali no es coherente (`COHERENCY_FEATURES=0`): lee la RAM vieja. Cada cuadro decía `0 textures refilled`. Ahora `shared_picture_fresh()` limpia la caché del IOSurface (SyncBO de HeroGPU) cuando su seed cambia y cada 30 cuadros. Sin probar.
- **0316 + hakios-gl con limpieza de caché (log `boot-0316`):** las limpiezas ocurren (20 anotadas), pero sigue igual: el fondo original de iOS 16 negro (algunos fondos sí andan) y Safari negro. Los fondos de iOS llegan como **ASTC 4x4** (`0x93b0`, 750x1334, 1004672 bytes): la T880 los acepta sin error y salen negros. `herodrm` ahora oculta a Panfrost los bits ASTC de `TEXTURE_FEATURES0` (20-23; `HERO_ASTC=1` los deja) y Mesa los decodifica por CPU al subirlos. Safari: el registro de creaciones de IOSurface se corta en las primeras 64 del arranque y los selectores se anotan una vez para todos, así que no se sabe qué pide WebKit; `0317` anota aparte las primeras 160 llamadas de WebKit/Safari con su respuesta. Además: `SWEET Sandbox: com.apple.WebKit.Ne privilege 10001 denied`.
- **0317 (log `boot-0317`):** `texture features 0xfffe003f: ASTC hidden` (pero en ese arranque no hubo subidas ASTC). Las llamadas de WebKit a IOSurface: crea superficies sin error (sel 0), puertos (35), sel 20/44/9; el proceso GPU de WebKit dibuja las páginas en superficies de 10 bits **`'w30r'` (750x1024) y `'b3a8'`**, y backboardd nunca hace textura de ningún formato de 10 bits "mostrado" (solo BGRA/RGBA de 8 bits): CoreAnimation sobre nuestro OpenGL ES no los muestra → negro. Causa: `/product artwork-display-gamut = "P3"` (iPhone X). `mkadt_herolte.py` pone `"sRGB"`; BOOT `xnu-boot-0317-srgb` = 0317 con ese ADT, sin probar.
- **Con el ADT sRGB (logs `boot-0317s`, `boot-0317s2`):** PosterBoard pasa a superficies `'BGRA'` (antes `'b3a8'`), pero el proceso GPU de WebKit sigue con `'b3a8'` (23) y `'w30r'` (5); Safari y el fondo original siguen negros. Desensamblado `WebCore::screenSupportsExtendedColor`: usa lo que le pasa el proceso de interfaz y si no, `MGGetBoolAnswer` con la clave ofuscada `Aixt/MEN2O2B7f+8m4TxUA`: la respuesta P3 sigue en la caché de MobileGestalt. `hero-run` borra una vez `SystemGroup/*/Library/Caches/com.apple.MobileGestalt.plist` (`mgcache.gone`); vale desde el arranque siguiente.

## Ideas del S9 (Scion, 2026-11-06)

Scion (fork de HakiOS, Galaxy S9) muestra la imagen sin copiarla (`fb_zc`, su PR 160): la superficie de pantalla de backboardd sale de un pool contiguo bajo 4 GiB y el IDMA de la pantalla apunta a ella en el siguiente refresco; el escalado lo hace el hardware de pantalla (VGF0). Además: `fb_ca_hz=120` (CoreAnimation a 120 Hz) fue su mayor ganancia, y la limpieza de caché de la GPU salta las páginas del pool (dos de 11 MB menos por cuadro). Sus fondos no están documentados.

Para el 8890 (kernel de Samsung `drivers/video/fbdev/exynos/decon_8890`, GPL; copia local en `C:\Users\amanc\herolte\ref`, fuera del repo):
- Canales IDMA: G0 `0x13951000`, G1 `0x13952000`, VG0 `0x13953000`, VG1 `0x13954000` (DISP0); G2/G3/VGR0/VGR1 `0x13e01000-0x13e04000` (DISP1). Los VG/VGR escalan (`VG_H_RATIO` 0x44, `VG_V_RATIO` 0x48).
- Dirección de lectura: `VG_BASE_ADDR_Y(n)` = 0x74 + 4n, sombra en 0xb74; tamaño en `VG_SRC_SIZE` 0x10 / `VG_IMG_SIZE` 0x18; `VG_PINGPONG_UPDATE` 0x1c.
- DECON_F: `WIN_CONTROL(w)` = 0x130 + 0x20w, canal en bits 14:12 (CHMAP); `SHADOW_REG_UPDATE_REQ` 0x60.
- **0320 (log `boot-0320`):** S-Boot usa la ventana 0 → canal **G1** (`0x13952000`): `IN_CON 0xff800000`, `SRC_SIZE 0xa0005a0`, `BASE_ADDR_Y(0) = 0xe2a00000`, sombra igual. G1 no escala.
- **0321-0323 + herosb/hero-run (2026-11-06, sin probar):** de Scion/S9+ (`danstronics/ios-s9plus-exynos`): 0321 hilos de interfaz de un A53 a un Mongoose apenas queda libre (su `sched_slow_secondaries`); 0322 doble buffer en G1 (segundo buffer `0x91000000`, `herofb2=0` lo apaga); 0323 sin timer coalescing (`sweetfb_tcoal=1` lo deja) e `IOMFBDisplayRefresh` 120 Hz (`sweetfb_cahz`); herosb sube a 60 los `CAFrameRateRange` de SpringBoard (`fps.off`); hero-run pasa widgets y demonios pesados a `PRIO_DARWIN_BG` (`widgets.fg`); CPU a 2288 MHz. CollectionsPoster ahora muere por SIGSEGV (`far` = fin de página) sin mensaje: falta simbolizar.
- **0323 en el teléfono (log `boot-0323`, "funciona muy bien"):** `HEROLTE FB2: two buffers` con flips alternando, `timer coalescing off; CoreAnimation told 120 Hz`, Mongoose a 2288 MHz, herosb sube los topes de fps. Sin muertes de jetsam (la RAM no limita hoy).
- **Fondo original (Clownfish):** el plist está bien y los `.ca` existen; `Background.HEIC` (1,4 MB) se decodifica (hero-run: `UIImage {460, 604}`). CollectionsPoster ya no muere en 0323, pero solo crea una superficie de 1x1 y ninguna textura del tamaño del fondo llega a backboardd. El SIGSEGV de 0320 fue en malloc dentro de `-[WKLegacyWallpaperBundleLoader _loadAllValidWallpaperBundlesFromLegacyLocation]` → `wk_colorWithHexString` (intermitente). Siguiente: muestras de `sweetsample=CollectionsPoste,PosterBoard` (BOOT `0323s`).
- Crashes simbolizados (boot-0323, `tools/herolte-dsc-sym.py`): Siri TTS/Kona/MacinTalk excepción en el arranque de PlugInKit (relanzados en loop); MusicWidgets `strlen(NULL)` en `-[MPMediaLibrary _MediaLibrary_coreLibrary]`; PassbookWidgets aserción Swift en FinanceKitUI; assetsd/mediaserverd excepción no atrapada en dispatch.
- **0324-0325 (log `boot-0325`):** límite de CPU de XNU (30 % de un núcleo) para los procesos con "Widge" en el nombre, y fuera los sintetizadores de voz que abortaban en loop: CPU en reposo de 225-290 % a 29-34 % de 800 %, CalendarWidgetExtension de 199 % a ~58 %, 0 crashes de TTS (antes 54).
- **🧠 ~3 GiB de RAM (0326-0329, 2026-11-07, "va de 10"):** port del `1512-sparse-ram-banks` de Scion/danstronics más cuatro arreglos propios del S7, donde los bancos extra están *debajo* del banco de arranque: (1) sin `kprintf` dentro de `arm_vm_init` (el UART se mapea recién en `serial_init`: cuelgue mudo en la etapa 7); (2) `pmap_object` por índice de página, no `pa - gPhysBase` (negativo: `vm_page_insert_internal ... past object bounds`); (3) fuera las zonas que S-Boot da en la línea de Linux y no en el DTB (`ess_setup=0x91200000`, `sec_tima_log=0x200000@0x92e02000`, `sec_avc_log`, `auto_summary_log`; TWRP `/proc/cmdline`); (4) VA de cada banco congruente con su PA (`ARM64_GRANULE_ALLOW_BLOCK`): el shim pagina en 4 KiB y `topOfKernelData` quedaba a 4 KiB de una página de 16 KiB, las sub-tablas de una página nunca se juntaban y fallaba el assert `tt_entry_free` de `pmap_destroy`. Bancos: `tools/herolte-adt-ram-banks.py` (3058 MiB).
- Las superficies de iOS están en el banco 2 (`0x880000000`): el IDMA es de 32 bits, así que no se pueden mostrar directo. Plan: doble buffer propio bajo 4 GiB (ventana libre `0x90000000-0xb0000000`), la Mali dibuja en el de atrás y se cambia `VG_BASE_ADDR_Y` en el blanking. Sin cortes y sin esperar el hueco de 1,9 ms. Después, escalar por hardware en un canal VG.

- **0330-0331 (2026-11-07, logs `boot-0330`/`boot-0331`):** reposo: con la pantalla apagada (Power) 3 s el clúster Mongoose vuelve a la frecuencia y el voltaje del bootloader (MNGS_PLL M=336 P=3 S=2 = 728 MHz, `vdd_mngs 0x3c` = 675 mV, divisores y EMA guardados antes de subirlo) y a 2288 MHz al encender; vsync a 5 Hz con la pantalla en negro. Funciona (`Mongoose to 728 MHz (screen off)` / `to 2288 MHz`). El TEMP del MAX77854 quedó fijo en 28,0 C (lo escribe Android): el límite térmico usa los cuatro TMU (`0x10060000`/`4000`/`8000`/`c000`, sin relojes propios; TRIMINFO bits 7:0 código a 25 C, 15:8 a 85 C; CURRENT_TEMP 0x40 bits 7:0): 31 C al arrancar, 45 C de pico; con 80 C (`herohot`) baja a 728 MHz, vuelve debajo de 70 C.
- **Apps:** `herolte-drop.py app=FILE.ipa|DIR.app` + hero-run (`/Applications` y LaunchServices). Rechaza binarios cifrados (FairPlay, App Store: el IPA de ipatool lo estaba) y los solo arm64e.
- **Blur negro (Biblioteca de apps, Hoy, Centro de Control), en pausa:** el censo de hakios-gl muestra que ds8/vrd/vrb/vcm se dibujan con nuestros programas y solo 61 "edr" y 66 "lub" (pantalla completa) quedan sin dibujar. Cuadro trazado (`gltrace_at` desde `gl.args`): cada recuadro se arma aparte como rectángulo gris (programa 78, 0,7256) y se pega con programa 0 (sin shader de CoreAnimation), coordenadas de textura en píxeles, y después de ese dibujo el framebuffer no se puede leer. El trazado ahora dice qué función es cada dibujo sin programa (hakios-gl a743004): siguiente paso si se retoma.
## 2026-11-12: reinstalación y fondo original

- **Reinstalación desde HyperOS** (backup de BOOT y EFS en la PC): raíz nueva de 4 partes (`e3cc2519…47c5`), drop con las librerías de 0333, BOOT `0331r`. Los primeros arranques se congelaban a los ~3 min: `hero-run` lanza a los 60 s el migrador de LaunchServices y `_LSPrivateRebuildApplicationDatabasesForSystemApps`; `lsd` al 125-130 % y SpringBoard esperándolo. Cortado, `database2.done` no se escribe y la reconstrucción empieza de nuevo en cada arranque. Con BOOT `0325` y sin tocar el teléfono terminó (`database rebuilt: 1`, 515 plug-ins, el hijo sale con 0) y mató de golpe ~29 extensiones (el fondo negro un momento). Después, `0331r` arranca normal. Pendiente en `hero-run`: marcar la reconstrucción hecha apenas vuelve y no matar al hijo a los 300 s.
- **Fondo original:** `CollectionsPoster` sí lo dibuja (superficies `420f` de 512x512 del HEIC, máscaras `L008`, BGRA de 1105x1160). En backboardd llega por `-texImageIOSurface` como superficie sin formato de 1105x1160 (4448 bytes por fila) que el kernel no pudo atar a la memoria del cliente (`not wired, copied`). El censo de hakios-gl (`c9741a6`, log `boot-c974`) la muestra **toda en cero** (1281800 de 1281800 píxeles): la copia se toma antes de que el cliente dibuje. `0332` ata solo las páginas de los píxeles (el tamaño redondeado puede pasarse del final de lo que el cliente reservó) y, si falla lectura-escritura, prueba solo lectura; anota los dos resultados.
- **Galería de fondos negra:** las miniaturas de 400x400 (también sin formato, copiadas) **sí tienen contenido**: ~40-60 % de píxeles en cero, opacidad en el byte 3 (RGBA), medias de color razonables. El negro de la galería viene de más adelante (dibujo o filtros), no de la copia.
- **0332 en el teléfono (log `boot-0332`, kernel `a0cec9c`):** el fondo ahora llega como 1380x1812 (5536 bytes por fila) y el kernel **sí** lo ata a la memoria del cliente, pero solo para lectura (`read-write 0x2, read 0x0`: la memoria del cliente es de solo lectura); los íconos chicos también se atan. El censo sigue en **cero** (2500560 de 2500560): la memoria misma está vacía cuando backboardd la usa, no es la copia. En la pantalla sigue sin verse. Sospecha siguiente: los mosaicos `420f` de 512x512 que decodifica `CollectionsPoster` (HEIC por VideoToolbox, sin decodificador HEVC por hardware en este teléfono) salen vacíos; falta un censo de esos mosaicos dentro de `CollectionsPoster` (libheroapp).
- **Causa del fondo original (log `boot-heic`, libheroapp `21943b5`+):** dentro de `CollectionsPoster`, `Background.HEIC` del pez abre bien con ImageIO (`public.heic`, 1380x1812) pero dibujado en un bitmap da **0 de 2500560 píxeles** distintos de cero: la decodificación HEIC/HEVC sale vacía sin ningún error (no hay decodificador HEVC por hardware y ImageIO no cae en uno por software). El kernel (0332) y hakios-gl ya no son el problema. Arreglo posible: convertir los HEIC de fondos a PNG al armar la raíz (`sips` en el workflow privado `ios-root`, reescribiendo las referencias del `.ca`), o un decodificador HEIC por software (libheif/libde265) dentro de libheroapp para todo iOS (Fotos y apps también).

## 2026-11-12 (noche): fluidez, la CPU y no la GPU

- **Medido (log `boot-heic`, `boot-prof` con `HERO_PROF=1`):** con movimiento la Mali está ocupada 22-29 % del tiempo; backboardd tarda 18-20 ms de CPU por cuadro (~30 trabajos de GPU por cuadro, ~1100 por segundo) y SpringBoard usa 120-160 %. El perfilador de backboardd: `mach_msg2_trap` 32,7 % y `surface_changed` 12,5 %; Mesa entero 13,9 %.
- **0333 (kernel):** `herolte_gpu_submit()` esperaba cada trabajo girando en `delay(10)`; ahora, después de 4 sondeos, duerme de a 50 us (`herogpu_sleep_us=N`; 0 = como antes). Solo para los trabajos de los clientes (`hg_run_nap`); la presentación y las pruebas de arranque siguen girando. **hakios-gl:** `surface_changed()` suma una octava parte de las filas por cuadro, rotando (un cambio se ve en 8 cuadros), en vez de la superficie entera. Commit `8c57e53`, BOOT `boot-0333.img` (receta de `0331r`: loader sacado de su BOOT, `herolte-banks2.adt`, línea de `payload-0331r.bin`; reproduce `0331r` byte a byte).
- **0333 en el teléfono (log `boot-0333`, poco movimiento):** CPU de backboardd por cuadro mostrado de ~88 ms (4 ventanas con >=15 fps en `boot-prof`) a ~60 ms (1 ventana). Muestra chica: hay que repetir con el mismo uso. En reposo `mach_msg2_trap` sigue en ~33 % de las muestras: lo que queda parece ser la copia a pantalla del kernel (`avg_copy_us` 3-5,5 ms por cuadro, ~17 % de un núcleo a 30 fps). Siguiente: presentar sin copia (como el `fb_zc` de Scion) y bajar los ~30 trabajos por cuadro.
- Drop final con hakios-gl `8c57e53` y sin `HERO_PROF`; BOOT `0333`. Teléfono apagado.

## 2026-11-13: presentación dormida y fondos en PNG

- **0334:** el trabajo de escalado de cada cuadro (`sweetfb_gpu=1`, 3-5 ms) también se espera durmiendo (`hgp_draw_locked` desde `AppleCLCD::present()` en el work loop, con solo `hg_mtx`); `herogpu_sleep_present=0` gira como antes. **En el teléfono (BOOT `0334`, drop `6684c12`):** el usuario lo nota más fluido y **calienta menos** que con 0331r/0332.
- **Fondos HEIC como PNG:** `tools/herolte-wallpaper-png.sh` (macOS, `sips`) convierte cada `.HEIC` de `/Library/Wallpaper` a PNG con el mismo nombre; el workflow `ios-root` lo corre y publica `walls.tar.gz` (los de 375w-812h, con `walls/list`). `hero-run` los pone sobre los HEIC desde el drop (`walls/N`, `walls/list`), sin reflashear la raíz. El workflow pasó a `macos-15` (`macos-14` ya no existe: el primer intento se canceló al instante).
- Scion (S9, Exynos 9810) tiene decodificación H.264/HEVC por hardware con el MFC v10 (`drivers/media/mfc/hakios.exynos_mfc.c`, APSL) y pantalla sin copia (`fb_zc`, pool bajo 4 GiB en `hakios.exynos_dpu.c`): candidatos para el S7 (8890: MFC de la misma familia; IDMA de 32 bits como el 9810).
- **🐟 Fondo original de iOS 16 en pantalla (2026-11-14):** `walls.tar.gz` de la release `ios-root-16.7.16-43472966859` (16 PNG, pez y WWDC 2022), rellenados a anchos múltiplos de 8 px (`tools/herolte-png-pad8.py`) y puestos por `hero-run` (log `boot-walls8`: `15 put`; censo en CollectionsPoster `public.png`, 2507808 de 2507808 píxeles con color). El crash de backboardd al abrir la galería (SIGSEGV en el memmove de QuartzCore, imagen de 5128192 bytes) venía de `ask_for_old_wallpaper()` de `hero-run` (SBSUIWallpaperSetImages con el pez): apagado salvo `oldwallpaper.on` (`54b4a00`). Sin crash ahora.
- **Galería de fondos:** sigue con miniaturas negras/blancas. Weather y Astronomy dibujan con Metal. `drawViewHierarchyInRect:afterScreenUpdates:` en vez de `renderInContext` para las vistas previas de PosterBoard (`b988536`, `preview.cpu` vuelve atrás) no cambió nada visible; no crashea. Pendiente: ver si las miniaturas pasan por los filtros/blur (el negro de los blurs) o por superficies del póster.
- **Blur del Centro de Control: funciona** (2026-11-14, el usuario lo ve desenfocado). Rastreos `boot-blur`, `boot-cc*`: las funciones 61 (`edr`) y 66 (`lub`) no son del blur: aparecen en todos los cuadros (ajuste final de la pantalla, valores neutros: `edr` [inf 1], `lub` [0.05 1 1]) y no dibujarlas no cambia nada. `gltrace_draws=N` ahora dispara con N o más (`c6165d1`).
- **Perfil con 0334 (logs `boot-prof2`, `boot-prof3`):** fps máximo 44,4 (antes 38,6); `surface_changed` 0,9 % (antes 12,5 %); GPU 23-33 %. `mach_msg2_trap` sigue en ~36 % de las muestras de backboardd. Llamadas a HeroGPU por 5 s con movimiento (`de36f17`): submit ~4700-5200 (1,65 s de pared, casi todo durmiendo), syncbo 150-175 (180-260 ms: limpieza de caché, ~1,3 ms cada una), create ~50-120 (35-46 ms), map ~50-110 (14-18 ms): ~0,1 núcleo en total; el resto del tiempo en el kernel no es HeroGPU (IOSurface, IOMobileFramebuffer, mensajes de CoreAnimation). La presentación cuesta `avg_copy_us` ~5 ms por cuadro (escalado por la GPU + `dc cvac` de 4 MB) y retiene `hg_mtx` mientras tanto: los trabajos de backboardd esperan. Siguiente: pantalla sin copia con escalado por hardware (VG de DECON_F, superficies de backboardd en un pool bajo 4 GiB), como el `fb_zc` de Scion.

## 2026-11-14: escalado por hardware (VGR0)

- **0335 (log `boot-0335`, solo lectura):** a los 30 s DISP1 está encendido (`status 0x3000f`), VGR0 (`0x13e03000`) parado (ratio 0x100000, IRQ 0x36) y su SysMMU (`0x13e30000`) deshabilitada y bloqueada (`ctrl 0x3`). DECON_F: `RESOURCE_OCCUPANCY_INFO_1 0x100000`, `RESOURCE_SEL_1 0x33033333` (el nibble de VGR0 distinto).
- **0336 (log `boot-0336`):** a los 40 s, SysMMU a `0` (bypass), VGR0 programado como `vpp_reg_8890.c` (750x1334 → 1440x2560, ratios 0x85555/0x85666, coeficientes de `vpp_coef.h`) leyendo una imagen de prueba en `0x92000000`, y la ventana 0 al canal 5 por 8 s. VGR0: `enable 0x4` (OP_STATUS), `irq 0x10001` (**FRAMEDONE**, sin error de lectura ni deadlock); DECON siguió a 60 Hz después (11 cuadros en 200 ms). Nadie miró la pantalla durante la prueba. **Después quedó el logo de Apple para siempre**, con iOS andando por detrás: la prueba coincidió con los flips de FB2 de backboardd; el flip 5 (a FB2) no se tomó, `hfb_give_up` vio la sombra ya en FB y no reescribió `0x74`, y al volver G1 tomó ese flip pendiente: mostró el cuadro viejo de FB2 mientras la GPU dibujaba en FB.
- **0337 (`753a4d6`):** `hfb_give_up` siempre apunta G1 a FB; la prueba corre a los 3 s del hilo de bus (antes de cualquier presentación, y no si los flips ya empezaron) y anota estado de DECON, interrupciones pendientes, ocupación de recursos y una medida de cuadros con VGR0 y de nuevo con G1.- **0337 en el teléfono (log `boot-0337`):** el usuario vio la imagen de prueba (cuatro colores, pantalla completa) y después iOS arrancó normal. Con la ventana 0 en VGR0 el panel recibió un cuadro cada 83,7 ms (75,5 ms leyéndolo, `pend` con bit 8 de FIFO): VGR0 en el oscilador de 26 MHz. De vuelta en G1, 60 Hz.
- **0338 (`dbe14cd`, BOOT `boot-0338b.img`):** los cuadros de iOS van por VGR0. La Mali dibuja el cuadro 1:1 (750x1334, 768 píxeles por fila) en FB o FB2 y VGR0 lo escala al panel, con los mismos dos buffers y flips (registros base/pingpong/sombra iguales a G1). La ventana 0 vuelve a G1 en FB cuando la CPU escribe el panel (copia de respaldo, fundido al apagar) y regresa a VGR0 en un cuadro de GPU posterior (como mucho una vez por segundo); error de lectura o flip no tomado: G1 para siempre. Relojes: los user mux `ACLK_DISP1_0_400_USER`/`ACLK_DISP1_1_400_USER` de CMU_DISP1 (`0x13F00000` +0x200/+0x204, bit 12; `clk-exynos8890.c` de Linux) pasan del oscilador a `gout_top_aclk_disp1_*_400` de CMU_TOP (`herovgrclk=0` los deja). La primera vez se miden los cuadros del panel: menos de 10 en 200 ms, vuelve a G1 para siempre. `herovgr=0` deja el escalado en la GPU; la prueba de colores pide `herovgrtest=1`. **En el teléfono: "más fluido"** (2026-11-14); falta el log.
## 2026-11-14 (noche): vibración y primer paso del decodificador de video

- **0339-0341: motor de vibración.** Del árbol de dispositivos del propio teléfono (TWRP `/proc/device-tree`, copia en `priv\dt-twrp`): `/haptic` pwm_id 1, período 37950 ns, duty 32500 ns, reg2 0x82, regulador `VDD_MOT_3.3V` = LDO34 del S2MPS16; `pwm@136c0000`, TOUT1 en gpd0-5 función 2; relojes del PWM en CMU_PERIC0 (+0x800 bit 8, +0x844 bit 0). El bloque háptico del MAX77854 (0x66, en el bus del medidor de batería, que ahora tiene un candado) como el MAX77705 de Scion (S9). `/dev/hakios-haptic` recibe las muestras del Actuator del plug-in de audio. 0339: S-Boot deja el prescaler 0 del PWM en 0x41 (15 pasos por período) y el motor se rechazaba; 0341 lo pone en 0 (987 pasos de 26 MHz). **El motor vibra** (prueba de medio segundo al arrancar, sentida). `herohaptic=0` sin motor, `herohaptictest=0` sin la prueba.
- **iOS todavía no lo usa.** `mkadt_herolte.py` agrega `/product/haptics` (closed-loop 1, supports-3rd-party-haptics 1, del DeviceTree.d22ap del IPSW 16.7.16); BOOT `0341` con `priv\herolte-banks3.adt`. `hero-run` borra el caché de MobileGestalt cuando cambia `mgcache.token` del drop. MobileGestalt responde `DeviceSupportsClosedLoopHaptics = true`, pero `AudioServicesPlaySystemSound(4095)` (sonda `haptics.probe` en hero-run) no inicia nunca la E/S del Actuator en mediaserverd. Diagnóstico en curso: `hero-oslog` (registro en vivo de logd con LoggingSupport, como test de hero-run) y una prueba de CoreHaptics con sus errores. Scion corre antes `sound_test springboard route`.
- **0340: MFC (sondeo de solo lectura).** `mfc0@152E0000` (ip_ver 0xe, 400 MHz, SPI 302), dominio `pd-mfc` PMU 0x105c4180, dos SysMMU (0x15200000, 0x15220000). En el arranque el dominio está **encendido** (`status 0x3000f`) y `ACLK_MFC_600` habilitado (`enable 0x1`). El firmware `mfc_fw.bin` (778268 bytes) está en la partición VENDOR (copia en `priv\fw`). Referencia: `hakios.exynos_mfc.c` de Scion (MFC v10, 9810) y su decodificador para VideoToolbox (`mfc_decoder.c`).
- Drop: `priv\drop-20261114` (gl.env sin `HERO_PROF`, `mgcache.token`, `haptics.probe`).

## 2026-11-15: el trabajo del Note FE en el S7 (0342-0344)

- **0342:** los parches de kernel del port del Galaxy Note FE (egemengunel/ios-a5xelte, rama `gracerlte`, 76abd2e; el mismo Exynos 8890, que partió de este port en 0331) fusionados a tres vías sobre 0332-0341, en un solo parche. Afuera: 0400 (dirección del panel del Note FE) y 0402 (voltajes ASV de ese chip). Conflictos: el bus del medidor lleva el motor (0339) y el cargador (0406/0411) bajo un candado; `hg_run()` espera la interrupción de la GPU (0415) o duerme (0333). Árbol de trabajo: `merge-notefe2` (fuera del repo), base sacada del buildtree de CI de 0341.
- **0343:** piso de brillo 64/255 (`herobrightmin`): el brillo automático, sin sensor de luz, pedía 1 y la pantalla quedaba negra (boot-0342).
- **0344:** en el S7 la espera por interrupción de la GPU (`herogpuirq`) y la cuenta de llamadas (`notefe_uc`) apagadas por defecto: boot-0342 promediaba 19,5 fps contra 31,4. Sin `herogov` en la línea de arranque; `herocap=coreduetd:20` queda.
- **Cámara frontal: funciona** (S5K4E6; mismos rieles S2MPB02 LDO5/6/7/13 y pines gpc0-4/gpc1-1/gpk0-2 que el Note FE, verificados en el árbol del teléfono). `hero-run` hace la secuencia del bot del Note FE con `cam.level=8` (`kern.notefe_cam=7`, reinicia mediaserverd, MobileGestalt); `gpu/camera` = libnotefecam.dylib, cargada por libheroapp con `cam.media=1`.
- **Bluetooth: funciona** (lista equipos). El módulo del S7 es **Semco** ("BCM4359C0 Grace SWB-B90S" tras el patch `bcm4359C0_semco.hcd` de VENDOR, en el drop como `bt-murata.hcd`). Hizo falta: `bluetoothd` fuera de `heronoexec`, su job con otra etiqueta en `launchd.plist` (drop con destino absoluto; launchd guarda su propia lista de deshabilitados) y el nodo ADT `/arm-io/bluetooth` (`bluetooth,n88`) + `/arm-io/isp` (`priv\herolte-banks4.adt`). BOOT `boot-0344b.img`.
- **El táctil necesita arrancar desde TWRP:** reiniciando desde iOS, la SRAM del APM no tiene su firmware (lo deja Linux/TWRP), el APM no responde y el táctil no tiene alimentación ("no supply").
## 2026-11-15: ¿iOS 18 en el S7? Medido

- **Shared cache de iOS 18.7.8 (iPhone XR, arm64e), `tools/dsc-lse-scan.py` vía `dsc-scan.yml`:** 609 M instrucciones en `__text`; **463.816 atómicas LSE** (iOS 16.7.16 arm64: 990 en 375 M, ninguna en libobjc/CoreFoundation/Foundation/UIKitCore/QuartzCore), 93.674 LDAPR/LDAPUR, **19,6 M operaciones PAC** a reescribir (más 9,2 M en el espacio HINT, NOPs en ARMv8.0). `objc_retain`, `objc_release`, `swift_retain`, `swift_release`, `os_unfair_lock_lock` tienen 1 LSE cada una; `pthread_mutex_lock` 2.
- **Costo de la emulación en el S7 (0345 = v80emu de la rama v80emu-test, `tools/ios/v80stress.c`, log `boot-0345`):** LL/SC nativo 13 ns; LDADDAL emulado **1364 ns (105x)**; LDAPR emulado 1696 ns; una PAC emulada ~1,4 us. Semántica: 31302 comprobaciones sin fallos; 8 hilos x 20000 atómicas mezcladas exactas. 4 fallos en el `si_addr` de las señales por fallo de página (el emulador reporta otra dirección).
- **Conclusión:** emular por trampas los `retain`/`release` (millones por segundo) es inviable; PAC y LDAPR se reescriben 4 bytes por 4 (Renegade de Bergamota; LDAPR -> LDAR); las LSE calientes necesitarían reescribir el cache con saltos a rutinas aparte (las frías pueden quedar en trampas, contando sitios con `kern.v80emu`). Más el kernel xnu-11215 con todos los drivers portados (rama `herolte-ios18`). Grande y sin garantía de quedar usable; el Edge 30 (ARMv8.2, LSE nativo) evita la parte de LSE.
## 2026-11-15 (tarde): iOS 18 en el S7, adelante igual

- **Decisión del usuario:** seguir con iOS 18 en el S7 (20 fps alcanzan; Wi-Fi/BT pueden faltar).
- **Kernel xnu-11215 (rama `herolte-ios18`):** `50fef0c` arregla la compilación (9162: MPIDR_CORETYPE_* en A5XELTE.h, UBSan verifier salteado para HEROLTE; 9079/9084/9095 sin lo que Bergamota ya trae). Compila todo; faltaba el enlace: `b266564` (9163) da stubs a sweet_early_*/sweet_reboot_note_panic y saca SweetAdreno para A5XELTE. Build de b266564 en CI, sin resultado todavía.
- **Cache de iOS 18.7.8 (`tools/dsc-tramp-space.py`, log `logs/dsc-tramp-space.txt`):** 463.816 LSE (ldadd64al 165k, ldadd64 151k, ldadd32* 99k, cas ~37k, casp ~870, swp ~6k). Relleno libre (ceros) entre imágenes: 7,8 MiB en 3836 huecos; dentro de los segmentos: 0. Con rutinas de 64 bytes caben 117.762 (48 B: 148.562); el resto queda en trampas. Hay que ubicar primero las imágenes calientes (libobjc, libswiftCore, libsystem_*, libdispatch, CoreFoundation, Foundation, UIKitCore, QuartzCore); la mayoría de los sitios están en Recon3D, WebCore, AppleCV3D, libusd, VectorKit. Otras clases: LDAPR 93.670, FP16 22.574, FCMA 2.455, SHA3/512 848, FJCVTZS 474, RCpc con desplazamiento 4.
- **`tools/ios18/v80strip.py`:** LDAPR/LDAPUR #0/STLUR #0 -> LDAR/STLR en el lugar; cada LSE -> B a su propia rutina LDXR/STXR (registros temporales guardados bajo la zona roja, NZCV preservado, CASP escribe de vuelta si falla la comparación), LDAPUR/STLUR con desplazamiento -> LDUR+DMB ISHLD / DMB ISH+STUR. `ios-tools` (9a00099) arma `v80stress-r`: 44 sitios reescritos, desensamblado revisado (capstone), ninguna LSE/RCpc restante.
- **Siguiente:** probar `v80stress-r` en el teléfono con iOS 16 (semántica y ns por atómica); modo cache de v80strip con prioridad a imágenes calientes; root de iOS 18 con Renegade (`ref/bergamota/tools/renegade`) + v80strip.
- **Kernel xnu-11215 en el S7 (2026-11-15, rama `herolte-ios18`, root de iOS 16 todavía en USERDATA):** BOOT 18k1/18k2 (`ed5bc42`): sólo marcas 1-7 (la consola A5 se apagaba a propósito en `arm_vm_init`). **9165** deja viva la consola temprana: alias de la pantalla en TTBR1 después de los low globals (con páginas de 4 KiB, `VM_MIN_KERNEL_ADDRESS` + un bloque cae en otra entrada L1 sin tabla; 18k3) y marcas 21-29 dentro de `arm_vm_init`. 18k4 (`baf6902`): pasa todo `arm_vm_init` y `kprintf` (marca 20) y entra en pánico al arrancar los secundarios: `cpu_common.c:855 cpu_signal == SIGPdisabled (0x8)`: la ventana de IRQ de 0208 en `SweetCPU::initCPU` tomaba la SGI propia antes que `processor_cpu_reinit()` de 11215. 18k5 (`cpus=1`, log `boot-18k5`): UFS y root montado, audio (el pitido), Wi-Fi conectado (WPA2), táctil, batería, GPU, APM; `init` queda en `herolte_wifi_early()` sin `en0` (un solo núcleo). **9166** saca esa ventana: 18k6 (`36bc7e8`, 8 núcleos) llega a launchd, y el launchd de iOS 16 sale: `initproc exited -- exit reason namespace 7 subcode 0x1: could not set up inheritance port` (libxpc; el userland de 16 no sirve con el kernel de 18, como se esperaba). v80emu ya estaba en la serie de 11215 (`9157-0400`). Siguiente: la raíz de iOS 18 (workflow `ios18-root`) en USERDATA (el usuario aprobó borrar USERDATA).
- **`v80stress-r` en el S7 (iOS 16, BOOT 0345, log `logs/boot-0345-v80r.txt`): TODO OK, 31.448 comprobaciones, 0 fallos** (los 4 fallos de `si_addr` de la emulación desaparecen: la rutina falla en espacio de usuario con la dirección real). **LDADDAL por rutina 19 ns** contra 14 ns de LL/SC nativo y 1364 ns por trampa; LDAPR -> LDAR 6 ns. Las rutinas de v80strip resuelven el costo de las atómicas de iOS 18.
- `90612e8`: rutinas más cortas (valor viejo directo en Rt cuando se puede: LDADDAL w8,w9,[x10] = 9 palabras) y `tools/ios18/v80strip_cache.py` (cache entero, por prioridad: runtime y UI primero; resto a v80emu; hashes de página recalculados). Plan sobre 18.7.8 en `dsc-scan`.

## 2026-11-21 — hero2lte: DECON DSC, eagl.c y crash de SpringBoard

- **Evidencia del dispositivo (`hero2lte`, TWRP + log persistente flush #22, 698.749 bytes):**
  - `/proc/device-tree`: el panel del S7 Edge (`s6e3hf4_wqhd`, `lcdtype=4411400`) usa **DSC** (`dsc_en=1`, `dsc_cnt=2`, `dsc_slice_num=4`, `mic_en=0`), a diferencia del S7 plano (`s6e3ha3_wqhd`, `mic_en=1`, `dsc_en=0`).
  - `HEROLTE DECON` en el log: `13 frames in 200 ms, period 16613 us, reading 11301 us, top line 2560` (~**115** ticks/línea de 26 MHz y 5,31 ms de blanking, frente a ~151 ticks/línea y 1,86 ms en `herolte`). Con `herovgr=0 herofb2=0` en la línea de arranque, el `SWEET_FB_LINE_TICKS = 151` fijo de `0298` despierta `showFired` hasta ~3,4 ms dentro del blanking y `gpuPresent()` (`avg_copy_us=2422..3370`) escribe `0xe2a00000` sobre el barrido de las líneas superiores (`0..340`).
  - Crash de `SpringBoard[27]` (`sig 6`, `objc_exception_throw` → `abort`, `bt 0x1e15e04b8 ... 0x1d3a530fc 0x1da7e5de4 0x2128b9998 0x1dca7834c`) al tocar el borde inferior (`634,2536 edge`), con `gestures.off` presente (`gestures 0, status bar hooks 2 asked 1 replaced 0`): `2513768` llamaba `keep_status_bar()` de forma incondicional devolviendo la clase base `_UIStatusBarVisualProvider_Phone` en lugar del proveedor concreto.
- **Cambios en el código (compilados localmente / parche validado, sin probar aún en el teléfono):**
  - `xnu/patches/0347-herolte-decon-line-ticks.patch`: calibra `AppleCLCD::fLineTicks` en vivo desde `DECON +0x8c` tras 180 ticks (`DISP_PLL` ya activo) para `rearmVsync()` y `showFired()`.
  - `gpu/hakios-gl/src/eagl.c`: deshabilita `GL_SCISSOR_TEST` durante `glBlitFramebuffer` en `target_to_surface()` para no truncar el copiado de frames parciales al `IOSurface`; corrige `rows_sum()` con paso 1 para `height <= 256`; evita `glDraw*` cuando `e->program == 0` y `plain_draw_begin()` devuelve `false`; limpia `e->bound[]` en `my_glDeleteTextures()`.
  - `gpu/eagl/src/herosb.c` y `gpu/eagl/src/heroapp.c`: solo reemplaza `_UIStatusBarVisualProvider_Fallback`/`Nil` tras llamar al método original (evitando recursión cuando una subclase hereda el método), mantiene `keep_status_bar()` bajo `!gestures.off` y agrega `NSSetUncaughtExceptionHandler` en `herosb.c`.

## 2026-11-25 — hero2lte: causa raíz y solución de los artefactos blancos+violetas en la barra de estado (DSC 38 MHz a 60 Hz)

- **Bisección verificada en el dispositivo (`hero2lte`, panel `s6e3hf4_wqhd`, DSC=2):**
  - Los artefactos persistían con `herogl=0` (software renderer nativo de Apple), `sweetfb_gpu=0` (copia CPU sin Mali/VGR0/FB2), `herovgr=0`, `sweetfb_tick=1`, `herosb=0` y `glblit=0`.
  - Con `herofb_test=1` y `herofb_test=2` (píxeles estáticos idénticos entre cuadros en `y=0..44`) los artefactos desaparecían, y con `HEROLTE SBCHK`/`DSTCHK` no hubo picos blancos anómalos en memoria.
  - **Causa raíz física (colisión de escritura vs lectura en la GRAM comprimida DSC del panel command-mode):** `0297` dejaba `DISP_PLL` en los `62,5 MHz` de S-Boot (para MIC 1:2 del S7 plano), escribiendo un cuadro DSC en `11,30 ms` frente al barrido interno del panel (~`16,3 ms`). Al adelantar el puntero de escritura al de lectura del decodificador DSC del panel, cada slice parcialmente sobrescrita se desincroniza (franjas rectas blancas/violetas). Comprobado variando `DISP_PLL` (`herodisp_mhz=N`):
    - `62,5 MHz`: `reading 11304 us`, `decon irq 0x1001100` (FIFO underrun), artefacto sobre toda la barra de estado (~2 %).
    - `48 MHz`: `reading 12969 us`, `decon irq 0x1001000`, el artefacto baja justo debajo de la barra de estado (~4 %).
    - `40 MHz`: `reading 15564 us`, `decon irq 0x1001000`, el artefacto baja a ~15 % desde arriba.
    - `26 MHz` (`herodisp=0`): `reading 23945 us`, 30 Hz, sin artefactos.
    - **`38 MHz` (`M=304, P=13, S=4`, VCO `608 MHz`, `xnu-boot-38mhz.img` `113dc6eb…5bc6`, log `udp_38mhz.txt`):** `HEROLTE DECON: window 0 on VGR0: 13 frames in 200 ms, period 16582 us, reading 16383 us`, `FB2` + `VGR0` activos, `decon irq 0x1001000` (sin FIFO underrun), **60 Hz completos y confirmado sin artefactos en toda la pantalla**.
- **Cambios (`xnu/patches/0351-herolte-dsc-disp-pll.patch`):**
  - Reprograma `DISP_PLL` a `38 MHz` automáticamente cuando `DECON +0x230` indica DSC (`0x11`, `hero2lte`), dejando `62,5 MHz` en `herolte` (MIC) y permitiendo ajuste por `herodisp_mhz=N` (`38..63`).
  - Acepta `G1 +0x18` (`IMG_SIZE`) además de `G1 +0x10` (`SRC_SIZE`) en `hfb_setup_locked()` porque `G1 +0x10` puede leer `0` durante el barrido activo.
  - Desactiva por defecto `herosbchk` y `herodstchk` para eliminar el escaneo de píxeles por CPU en cada cuadro.
- **Otros arreglos en `gpu/eagl/`:**
  - `heroapp.c`: deshabilita `+[BWCoreImageFilterRenderer prewarmPortraitFilterVersion:semanticStyleFilters:]` en `mediaserverd` (evita crash `sig 11 pc=0x0` cada 10 s cuando `cam.media=0`), y resuelve `UIGraphics*` / `NSSetUncaughtExceptionHandler` vía `dlsym` sin enlazar `UIKit`.

## 2026-11-26 — hero2lte: 60 Hz sin artefactos (`M=303`), triple buffer VGR0 y optimización GPU/CPU (`0352`–`0356`)

- **Display 60 Hz sin artefactos (`0354`–`0355`):**
  - `M=301` (`37,625 MHz`, `16546 us`) y `M=302` (`37,750 MHz`, `16492 us`) perdían un TE de cada dos (30 Hz).
  - **`M=303` (`37,875 MHz`, `reading 16437 us`, `period 16582 us`, `decon irq 0x1001000`)**: 60 Hz reales con `VGR0` activo y confirmado en el teléfono sin artefactos en toda la pantalla.
- **Rendimiento GPU/CPU hacia 60 fps (`0352`–`0356`, `herodrm.c`, `eagl.c`):**
  - `0352`: espera VSYNC fuera de `hg_mtx`, fast-poll corto (`2 us` hasta `500 us`), `kHeroGPUSubmitBatch` (hasta 64 trabajos/syscall), omisión del `dc cvac` redundante de 4,1 MB en `gpuPresent()` con `herogl=1`.
  - `herodrm.c` + `eagl.c`: envíos asíncronos en lote (`HERO_ASYNC=1` por defecto), pool de BOs transitorios en espacio de usuario (hasta 2 MiB c/u, 24 MiB total), búsqueda O(1) de texturas/FBO/dimensiones, `check_errors=0` por defecto y omisión del `dc civac` por cuadro en targets de pantalla.
  - `0354`–`0355`: decodificación TMU de 9 bits (backport de `9197` de upstream) + escalón térmico suave (`2288 -> 1976 MHz` a `74 °C`, `728 MHz` a `86 °C`); corrección de `EP_INT` en `sweet_usb.c` y suscripción UDP (`sub`/`sub_all`/`twrp`) sobre Wi-Fi (`en0`) además de USB (`ue0`).
  - `0356`: **triple buffer mailbox en `VGR0`** (`0xe2a00000` / `0x91000000` / `0x91500000`, `herofb3=1`), eliminando la espera VSYNC de `10–17 ms` sobre `fWorkLoop`.
- **Medido en vivo (`0356`, `750x1334`, log `/tmp/live_0356_wifi.txt`):**
  - `A5XELTE FB: frames=218 elapsed_ms=4973 fps=43.8 avg_copy_us=951 max_copy_us=1157 swaps=218 overwritten=0` (antes de `0356`: `avg_copy_us=9678 max=17771 overwritten=74`).
  - Cuadros en `backboardd`: Home Screen `5,8–11,5 ms` (85–118 draws), Control Center `16,35 ms` (183 draws); Mali ocupada ~21 %; confirmado visualmente casi 60 fps en Home Screen y cero artefactos.
- **Cola FIFO en kernel + `HakiosWaitsForGPU` (`0357`, `44bf4d1`, log `/tmp/live_0357.txt`):**
  - `herolte_gpu_enqueue()` + `hg_worker_thread` (anillo de 256 trabajos en kernel, `hg_q_done` actualizado tras cada trabajo individual) y `HakiosWaitsForGPU=true` en `AppleCLCD` (la espera ocurre en `fWorkLoop`, no en `glFinish()` de `backboardd`).
  - `create` bajó de `106 BOs / 74 ms` a **`9 BOs / 11,4 ms`** (6,5× menos overhead de BOs), `submit calls` bajó de `1656 ms` a **`301 ms`** (5,5× menos), promedio global de cuadro bajó de `11,8 ms` a **`7,48 ms`**, `134–137 draws` en **`12,97–13,14 ms`**, `avg_copy_us=837 us`, `overwritten=0`, SoC estable en `77 °C` (máx. `79 °C`, sin caer a `728 MHz`).
- **Resolución `@3x` (`0358`, `55c9cbf` + `52fa505`, logs `/tmp/live_0358_1440.txt` y `/tmp/live_1242_nowait.txt`):**
  - `0358` amplía los slots de presentación GPU de 8 MiB a **16 MiB** (`4096` páginas), habilita `sweetfb_gpu=1` en modo nativo (`!fScaled`) y agrega un 3er buffer de pantalla completa en `0x94000000` (`GPU VA 0x0c000000`, `herofb3_full=1`) para triple buffer en `G1`.
  - Probado en **`1440x2560`** (`11,6–16,3 ms` en Home Screen, `avg_copy_us=3,0 ms`, Mali ~30–35 %, cero artefactos) y en **`1242x2208 @3x`** (iPhone 8 Plus Retina HD, relación 16:9 exacta con `mgcache.token` renovado): UI `@3x` correcta y sin artefactos.
  - `52fa505` (`herodrm.c` + `eagl.c`): compara `timeout_nsec <= clock_gettime(CLOCK_MONOTONIC)` en `drmSyncobjWait()` y omite el `glFenceSync` extra de Freedreno cuando `wait_for_frames=0`. En `1242x2208 @3x`, `wait` cayó de **`502,8 ms` a `1,5 ms`** (`335×` menos espera bloqueante; `frame 1000: 2,06 ms`, `frame 900` de 133 draws: **`10,38 ms`**, `frame 880` de 142 draws: **`16,40 ms`**).
- **`VGR0` a `1242x2208 @3x` + espera exacta de secuencia `SwapEnd` (`0359`, `a10d25d`, log `/tmp/live_0359_1242.txt`):**
  - `AppleCLCD::swap()` guarda `fPendingGpuSeq = herolte_gpu_tail_seq()` y `showFired()`/`vsyncFired()` esperan exactamente esa secuencia (`max_copy_us` baja de `56,9 ms` a **`5,18 ms`** sin sobre-espera de cuadros futuros).
  - `hvg_stride_px(w)` dinámico (`1280` px para `1242x2208`, `11,3 MiB` sobre los 3 buffers de 16 MiB `0xe2a00000` / `0x91000000` / `0x94000000`): `HEROLTE VGR0 PRESENT: window 0 on VGR0 (1), 1242x2208 scaled to the panel`, `13 frames in 200 ms, period 16581 us, reading 16437 us`, `decon irq 0x1001000`.
  - Con `herocap` + `herowidgetcap=10` (widgets bajaron de ~60 % a ~20 %): cuadros pesados de Home Screen en `@3x` bajaron a **`8,38–12,78 ms`** (129–143 draws), `avg_copy_us=3,98 ms`, `overwritten=0`; único límite restante para 60 fps sostenidos es el escalón térmico de `86 °C -> 728 MHz` bajo carga continua con `2288 MHz` / `650 MHz`.
- **Zero-Copy real en `VGR0` + shrinker `PANFROST_MADVISE` (`0360`, `6d0bee3` + `53cd00f`, log `/tmp/live_0360_zc.txt`):**
  - Causa del respring de `backboardd` en `0359`: `herodrm.c` respondía `retained = 1` a `PANFROST_MADVISE` sin purgar BOs `DONTNEED`, agotando el espacio VA de usuario de 1 GiB (`977 MB`, `512/512` tablas L3) → `CREATE_BO` fallaba con `ENOMEM`. Arreglado en `53cd00f` con tabla de handles virtual y purga proactiva por encima de 96 MiB (y purga total bajo presión).
  - `0360` (`herozc=1`, ADT `1242x2208` con 48 MiB reservados en `0x94000000..0x97000000`): las superficies full-screen de `backboardd` se asignan directo en `0x94000000`/`0x95000000`/`0x96000000` (`11,3 MB` contiguos c/u) y `notefe_zc_flip()` hace flip sin bloqueo ni copia Mali directamente en `VGR0` (`VGR0 +0x74 = pa; VGR0 +0x1c = 1`).
  - Medido en vivo en `1242x2208 @3x`: **`47,0 fps`** (`237 cuadros en 5,04 s`, `overwritten=0`, `gaps=183/34/8/12`), cuadros de Home Screen en **`7,12–12,87 ms`** (117–143 draws), cero artefactos y cero crashes por VA. Pendiente: control de brillo por hardware OLED (el dimming anterior era por shader Mali en la copia que zero-copy omitió).
- **Brillo OLED por hardware sobre DSIM (`0361`, `7f97b6d` + `1d9d48b`, `xnu-boot-0361-hwbl.img` `c913d7f4…285a`):**
  - `hg_bright_thread` envía la secuencia AOR de Samsung `s6e3hf4_wqhd` durante V-blank enmascarado (`0xF0 5A 5A`, `0xFC 5A 5A`, `0xB1 <hi> <lo>` con `off = 12..2520`, `0xF7 0x03/0x00`, `0xFC A5 A5`, `0xF0 A5 A5`), activado automáticamente en paneles DSC (`herohwbl=0` lo apaga) y omitiendo doble atenuación en el shader Mali.
  - **Confirmado funcionando en el teléfono** bajo zero-copy `VGR0` (`1242x2208 @3x`): el control de brillo de iOS atenúa y sube el panel OLED real en hardware (`SoC 77 °C` máx. `79 °C`).

## 2026-11-27 — hero2lte: cámara frontal S5K4E6, íconos completos (`0362`), fuga VA corregida y Dropbear SSH

- **Íconos a media dibujar (`0362`, `2c27306`):** `IMG_0002.PNG` + log confirmaron que los íconos de 180×180 (Shortcuts/Podcasts/Notes/Messages) quedaban congelados a ~10 filas (`1386/32400` px) porque `SweetSurface.cpp` solo cableaba `IOSurfaceAddress` alineadas a 16 KiB y copiaba una foto estática `copyin()` en direcciones desalineadas (`0x116fea380`). `0362` cablea también direcciones desalineadas con `IOMemoryDescriptor::withAddressRange()`.
- **Fuga de 1 GiB de VA GPU en Fotos (`374d362`):** `herodrm_surface_forget()` llamado desde `eagl.c:image_forget()` libera los handles/VA de `IOSurface` importados al borrarse la textura; confirmado sin respring de `backboardd` al abrir fotos guardadas.
- **Cámara frontal S5K4E6 (`0363`, `4812527`, `8684d78`):**
  - El hardware frontal en `hero2lte` es idéntico al de `herolte`/`gracelte` (`S5K4E6` en CSIS2 `0x14100000`, S2MPB02 LDO5/6/13); habilitado con `cam.level=8` y `cam.media=1` (guarda JPEG con *Most Compatible*).
  - `0363`: agrega `0x0383 = 3` (`x_odd_inc`) y `0x0387 = 3` (`y_odd_inc`) para binning 2×2 real de campo completo (`1304x980` centrado y sin estiramiento), escribe `0x0220` (ganancia analógica R/B de S5K4E6 junto a `0x0204`, eliminando destellos rosados/verdes al panear) y expone `kern.notefe_cam_{flip,xinc,yinc}`.
  - `0364`–`0366` + ISP (`5dd5d79`): flujo nativo **5 MP (`2608x1960`)** en anillo 4×10 MiB (`kern.notefe_cam_full=1`), lectura directa **16-bit RAW10** sin empaquetado CPU (`kern.notefe_cam_raw16=1`, `format=2`), mapeo cacheable **`kIOMapCopybackCache`** en `notefe_physmap_cached()` (`0366`, antes `kIOMapDefaultCache` mapeaba `0xd0800000` como I/O sin caché a ~100 MB/s -> `read` bajó de `98–124 ms` a **`16–33,3 ms` = 30 fps reales** en `camprobe`) y renderizador `RAW16 -> NV12` en una sola pasada de punto fijo Q10 (`give`: `163 ms -> 22,9 ms`, `measure`: `30,7 ms -> 2,0 ms`, nitidez `g1` en fotos 5 MP ×3,4 de `81k` a `278k`).
  - `camera_device.c` + `camera_isp.c`: Bayer `GBRG (2)` (`SENSOR_OUTPUT_FORMAT_RAW_Gb` con `0x0101=3`), matriz sRGB CCM (`sat=0.6`), roll-off de altas luces a blanco neutro antes del CCM (elimina reflejos fucsia `(255,139,255)`) y retención de AWB durante rampas de exposición (evita destellos rosados/verdes al cambiar brillo).
- **Dropbear SSH sólo por clave pública (`7e7d272`, `17e813f`):** `dropbear 2025.87` (`DROPBEAR_SVR_PASSWORD_AUTH 0`, clave ED25519 en `/var/root/.ssh/authorized_keys`), `dash 0.5.12` (`/private/var/herolte/bin/sh`), `scp` y `herobox` verificados en vivo por USB (`192.168.7.2:22`) y Wi-Fi (`192.168.1.27:22`).
- **Cámara trasera 12 MP Sony IMX260 + S5C73C3 + AF AK7371 (`0367`–`0375`, `d4e9a72` + `7625bb5`):**
  - Sonda Stage 1 (`0367`): identificó el sensor trasero del S7 Edge como **Sony IMX260 (`0x0260`)** en `I2C0` (`gpc2-0/1`, addr `0x1A`), `CSIS0` (`0x14000000`, `v4.01`), `SysMMU` `0x140E0000`, `PHY0` `0x144F1040` / PMU `0x70C`.
  - `0368`–`0373`: confirmado el compañero **Samsung S5C73C3 (`0x73C3`, `0x3D`)** en serie (`IMX260 -> 73C3 -> CSIS0`). Carga de `companion_fw_imx260.bin` (234 KB, automático en arranque por `hero-run`) por SPI bit-banged en `gpc3-4..7` (`v=0x10a1`, `api_init_done=1`), orden de encendido `CSIS0 -> 73C3 StreamEnable -> 10 ms -> IMX260 StreamOn`, y secreto de placa S7 encontrado en `fimc_is_fw2_imx260.bin` (`IMX260_DPDN_D0D2_Swap`): **`0x40AD=0x01`** (inversión DP/DN) + carriles **`02,01,03,00`** (`0x40B8..BB`). Resultado: `73C3` 22 cuadros (`0` errores) y `CSIS0` 4 carriles 27 cuadros (`2016x1512@30fps` RAW10 16-bit).
  - `0374`–`0375`: orden Bayer corregido a **`GRBG (1)`** (`OTF_INPUT_ORDER_BAYER_GR_BG`, colores correctos confirmados en cámara), rieles OIS (`LDO17` 1,8 V / `LDO15` 2,8 V / `LDO14` 2,8 V) energizados para **autoenfoque VCM AK7371** en `I2C2` (`gpc2-4/5`, `0x0C`, verificado `pid=0x09, dat=0x33, r0=0x3c, r2=0`, rango calibrado `220..880`, `21–25 fps` en ambas cámaras) y SPI acelerado ×6 (sin `dsb sy` por bit).

## 2026-11-28 — hero2lte: optimizaciones GPU 60 fps (`0376`–`0378`)

- **Limpieza real de superficies importadas (`18c05ba`):** `eagl.c:image_forget()` llama a `hakios_gl_surface_forget()` -> `OSMesaSweetForgetSurface()` (`hero_hw_surface_forget`), liberando `pipe_resource` + VA GPU al borrarse la textura (elimina la fuga de 1 GiB de VA sin tope artificial).
- **Encolado FIFO por lotes (`0376`, `550d5e4`, `d8df22a`):** `kHeroGPUEnqueueBatch` (hasta 32 pares `(jc, js)` por llamada IOKit) redujo el tiempo de IPC de envíos **×10–15** (`enq 5900/337 ms` -> `enqb 499/46 ms` para `9738` envíos), con seguimiento exacto del `seq` real del kernel y `drmSyncobjWait` bloqueado.
- **Mapeo GPU sin bloqueo + MMU diferido + escalera térmica 4 pasos (`0377`, `06df7f1`, `cddb12a`):** `hg_pt_mtx` dedicado + `hg_mmu_dirty` eliminó el bloqueo de `CREATE_BO`/`FREE_BO` detrás de trabajos Mali (`create`: `3,76 ms` -> **`0,27 ms`/BO**, ×14 más rápido); escalera térmica suave `2288 -> 1976(74°C) -> 1664(80°C) -> 1456(85°C) -> 728(91°C)` + gobernador `herogov=1` por defecto (cuadros de 700 llamadas GL en `10,9–15,3 ms` incluso a `85 °C`, en vez de `43–70 ms` a `728 MHz`).
- **Pipeline hardware dual-slot Mali-T880 + hilo de presentación dedicado (`0378`, `42b909b`):** superpone `JS0(k)` (fragment) y `JS1(k+1)` (vertex/tiler) en paralelo con `JS_CONFIG_END_FLUSH_CLEAN` + `JS_CONFIG_ENABLE_FLUSH_REDUCTION`, y saca `herolte_gpu_wait_present` + flip `VGR0` de `fWorkLoop` a `AppleCLCD::presentThread`. Verificado en vivo en `1242x2208 @3x`: **`43,2 fps`** sostenidos (`215` cuadros / `4975 ms`, `missed=0`, `overwritten=0`, `gaps=155/36/12/12`, cero fallos GPU).
- **Touch-boost instantáneo (`0379`, `c01378d`), NEON `rows_sum` + limpieza sin drenaje (`35be19d`), `GEM_CLOSE` diferido (`c1033f6`) y fijación big.LITTLE (`0380`, `1c6a266`):**
  - `herolte_touch.c` -> `herolte_touch_boost()` despierta Mongoose en `<0,5 ms`; `rows_sum()` vectorizado con ARM64 NEON 4×16B (`surface_changed` era 2,0 % de `backboardd` en `HERO_PROF`); `herodrm_surface_clean()` evita drenar la GPU al limpiar texturas de entrada (`syncbo` ×10 más rápido); `defer_free[256]` evita bloqueos de `GEM_CLOSE`.
  - `0380` fija el hilo de render OpenGL ES de `backboardd` al núcleo grande **Mongoose `cpu 4`**, `hg_worker_thread` a **A53 `cpu 1`** y `presentThread` a **A53 `cpu 2`**: eliminó por completo los picos big.LITTLE de `30–40 ms` (todos los cuadros de 600–830 llamadas GL bajaron a **`9,0–14,8 ms`**) y llevó la fluidez activa a **`50,4 fps`** (`251` cuadros / `4976 ms`, `gaps=177/66/7/1`, `missed=0`) a resolución nativa `1242x2208 @3x`.
- **Seguimiento exacto de `syncobj` (`f0f5213`), fijación de `SpringBoard` en `cpu 5` y reconexión USB en caliente (`0381`, `dfb247a`):**
  - `herodrm.c`: tabla `syncobj_seq[4096]` + estampado por trabajo en lotes colapsó `drmSyncobjWait` de **`339,6 ms` a `0,0 ms`** (`wait` total `1,5–4,9 ms / 5 s`).
  - `0381`: `SpringBoard` fijado a **Mongoose `cpu 5`** alcanzó **`99,6 %` a 60 Hz** en desplazamiento del Home Screen (`gaps=228/1/0/28`, `avg_copy_us=3621`, `overwritten=0`) y **`52,7 fps`** (`263` cuadros / `4986 ms`, `gaps=217/39/0/7`) en animaciones pesadas de Control Center / App Switcher a `1242x2208 @3x`.
  - `sweet_usb.c`: `ud_unconfigure()` + `DEPCMD_ENDTRANSFER | ForceRM` con seguimiento de `xfer_rsc[8]` al desconectar/resetear; **confirmado en el teléfono** que desconectar y reconectar el cable USB restaura `ue0` (`192.168.7.2` + SSH) limpiamente sin reiniciar.
- **Pool BO kernel de 64 MiB, DVFS ocioso G3D, backoff USB/BT y brillo mínimo OLED real (`0382`, `ceecbda`):**
  - `HeroGPU.cpp`: pool por cliente de hasta 48 BOs normales (`<= 64 MiB`) conservando páginas físicas + VA GPU + mapeo de usuario (`IOMemoryMap`). Verificado en vivo a `1242x2208 @3x`: **`59,0 fps` / `56,8 fps` / `64,1 fps`** sostenidos (`gaps=258/31/2/3`, `263/49/7/0`, `bo_blk=0/0,0ms`, `syncobj=0/0,0ms`, `missed=0`).
  - `herolte_gpu.c` + `sweet_usb.c` + `herolte_gl.c`: DVFS ocioso de Mali-T880 (`650 MHz @ 700 mV` <-> `260 MHz @ 600 mV` tras 1 s ocioso), backoff adaptativo USB (`1->5 ms`) y BT (`1->10 ms`), `a5fb_keep_on=1` retirado y `herobrightmin=12` + `kern.herolte_aor_max=2531` (`0x90 0xE3`, máximo de fábrica Samsung `s6e3hf4` sin aplastar grises).
- **Blur de App Library, gradiente de Lock Screen, auto-bloqueo 30 s y pulido 60 fps (`0383`, `bed8580`, `ee5674e`, `d7495d3`):**
  - `eagl.c` (`bed8580`): corregida la composición Porter-Duff `source-over` en `vibrant_fragment`, `vibrant_copy_fragment` y `group_over_fragment` (`a = s.a * layer.a; result = vec4(s.rgb * a, a) + behind * (1 - a)`). **Confirmado en el teléfono**: arregló tanto las tarjetas negras en **App Library** (ahora translúcidas/esmeriladas) como el gradiente negro / salto de brillo del **Lock Screen**. (Pendiente: el fondo de Safari Tabs llega con `GL_TEXTURE_BINDING_2D == 0` desde `MobileSafari`/CoreAnimation, no por un shader `vcm`/`lub`.)
  - `herosb.c` (`ee5674e`): intercepta `-[SBIdleTimerGlobalCoordinator resetIdleTimerForReason:]` para filtrar la tormenta cada `1,0 s` de `"IdleTimerReset"` causada por los reintentos de `SBTelephonyManager` sin `CommCenter` (`CTServerConnection error (2, 5)`). **Confirmado en el teléfono**: el **auto-bloqueo/reposo tras 30 s** y el **despertar con el botón Home** funcionan correctamente.
  - `0383` (`d7495d3`): pool BO kernel ampliado a **128 MiB / 96 ranuras** con `dc zva` + `dc civac` (`create 270 / 70,1 ms` = `0,26 ms/BO`), `thread_wakeup` protegido por `hg_q_waiters`, `hg_aor_max=2531` por defecto y umbrales térmicos `76/82/87/92 °C`.
- **Arreglo de apagado de pantalla, despertar 60 Hz y blur de Safari Tabs (`0384`–`0385`, `9f78caa`, `2340322`, `4744d30`):**
  - `0384` (`9f78caa`): `AppleCLCD::presentThread` vuelve a comprobar `fPowerOff` tras esperar a la GPU, `notefe_zc_flip()` bloquea reentradas a `VGR0` con `herolte_screen_off_at != 0` y `vsyncFired()` asegura salida de `VGR0` durante todo el fundido. **Confirmado en el teléfono**: el apagado de pantalla siempre va a negro puro sin quedar atascado atenuado.
  - `herosb.c` (`4744d30`): reemplaza el `PBUIFakeBlurView` roto sin Metal (`PBUIMaterialCompositor renderer == nil`) dentro de `PBUIWallpaperEffectViewBase` por un `UIVisualEffectView` real (`UIBlurEffectStyleSystemChromeMaterial`) sobre el fondo en vivo. **Confirmado en el teléfono**: **Safari Tabs** ahora muestra el fondo de pantalla desenfocado real en lugar de negro.
  - `0385` (`2340322`): `wakeVsync()` saca `fVsync` del temporizador de 200 ms (5 Hz), dispara `herolte_touch_boost()` en Home/Power/encendido y limpia `hvg_left_at`.
- **Fotos sin miniaturas corruptas y despertar/apagado de pantalla a 60 fps (`0386`–`0388`, `a9c812b`, `0555745`, `62f3f7b`, `03eea8a`):**
  - `0386` (`a9c812b`): espera a V-blank antes de enmascarar `HW_TRIG` en `hg_bright_thread`, reentrada `VGR0` sin bloqueo de `hg_mtx` y `herolte_wake_boost()` (Mongoose 2288 MHz + G3D 650 MHz antes del primer cuadro al pulsar Home/Power).
  - `0387` (`0555745`): implementados `trapIncrementUse`/`trapDecrementUse` reales en `SweetSurface.cpp` actualizando `state+0x18` (`uint32_t use[2]`, verificado en vivo `IOSurfaceIsInUse: 0 -> 1 -> 0`). **Confirmado en el teléfono**: arregló por completo las miniaturas medio mezcladas / de otras fotos / rosas en **Fotos (Recientes y Todas las fotos)** causadas por `CVPixelBufferPool`/`CMPhoto` reutilizando superficies aún en uso.
  - `0388` (`62f3f7b`): pausa `hg_bright_thread` durante `hvg_measuring` (`VGR0` pasa a **60,3 Hz** / `13 cuadros en 200 ms`), reemplaza las 7 pasadas no cacheadas de lectura-modificación-escritura del apagado de pantalla por un único `bzero()` (eliminó el efecto cortina lento al apagar) y evita mostrar `fPending` viejo al despertar.
  - `eagl.c` (`03eea8a`): `my_attachImage()` inicializa los destinos espejados (`surface_mirrored`) con `glTexImage2D(..., NULL)` + blit GPU `mirror -> texture` en vez de `surface_changed()` + `surface_to_texture()` por CPU sobre 11,3 MB de RAM de pantalla Write-Combining no cacheada (eliminó el congelamiento de **`840 ms`** en el despertar de pantalla y redujo el cuadro 1 de **`884,8 ms` a `37,8 ms`**, ×23). **Confirmado en el teléfono**: animación de despertar fluida.
- **Diagnóstico en vivo de calor en reposo con pantalla apagada + mitigaciones (`0389`–`0390`, `hero-run`, `herolte-disabled.list`):**
  - **Medido en vivo por SSH + UDP `:5140` (pantalla apagada, reposo, `alive 4200 s`):** `HEROLTE POWER: SoC 57 C (big 55, little 57, GPU 56, ISP 57; most 58), battery reg 33.1 C, Mongoose down, screen off, low 60000 ms`, `TOP 5s: coreduetd 30% kernel_task 11-12% wifid 2-3% | all 47-54% of 800%` (con picos de `AccessibilityUIS 35%`, `xpcproxy 6%`, y spam `task_info:5420 239[mediaserverd]` ~5×/s). Al pausar `coreduetd` en vivo (`kill -STOP`), el total bajó de **`49%` a `17%` de 800 %**.
  - `tools/herolte-disabled.list` + `gpu/eagl/test/hero-run.c` (**compilado localmente**): agrega `com.apple.coreduetd` y `com.apple.SiriTTSService.TrialProxy` a `disabled.list`, y reduce el sondeo `proc_listallpids()` de `widgets_to_background` de 5 s a 30 s tras los primeros 2 min.
  - `xnu/patches/0389-herolte-idle-polling-and-timer-coalescing.patch` (**validado `git apply`**, pendiente CI y prueba en el teléfono): elimina sondeos por temporizador en reposo (`ha_feed_thread` y `hap_thread` pasan de 500 Hz a bloqueo por eventos, `ht_thread` 250 ms con pantalla apagada, `a5_keys_thread` 25 ms, `ud_thread` 15/50 ms, `ud_log_thread` 250 ms, `nbt_thread` 50 ms, `hw_service` 50 ms despierto por TX, `hg_bright_thread` 5 s, `hg_power_thread` 1 s, `AppleCLCD::vsyncFired` se detiene en pantalla apagada), reactiva `mach_timer_coalescing_enabled` al apagar la pantalla (`herotcoal_off=1`) y limita a 4 mensajes el warning `task_info(flavor=22)`.
  - `xnu/patches/0390-herolte-screen-off-domains-gpu-disp-and-apollo-dvfs.patch` (**validado `git apply`**, pendiente CI y prueba en el teléfono): apaga dominios sin uso (`pd-mfc`, `pd-isp1`, `pd-isp0` tras el arranque, `heropd_idle=1`), apaga núcleos Mali en reposo (`herogpu_coreidle=1`) y `pd-g3d` en pantalla apagada (`herogpu_pdidle=1`, con caché de registros ID para `herolte_gpu_reg`), envía DCS `0x28`/`0x29` (`DISPLAY_OFF`/`ON`) + máscara de `HW_TRIG` (`herodisp_off=1`), y agrega DVFS de Apollo A53 en pantalla apagada (`1066 MHz @ BUCK3` → `533 MHz @ 700 mV`, `heroapollo_dvfs=1`).
  - `xnu/patches/0391-herolte-apm-lock-touch-ldo-gating-and-psci-probe.patch` (**validado `git apply`**, pendiente CI y prueba en el teléfono): agrega `ht_apm_mtx` para serializar el buzón APM entre `herolte_touch` y `herolte_gpu` (DVFS MNGS/APOLLO/G3D), apaga `LDO33`/`LDO32` del `sec_ts` tras 2 s con pantalla apagada bloqueando `ht_thread` hasta despertar (`herotouch_pwoff=1`), y registra `PSCI_VERSION` + `PSCI_FEATURES(CPU_OFF/CPU_SUSPEND)` al inicio.
- **Verificado en `hero2lte` (`0391b`, CI run `46255332965`, kernel `bcdb8627…`, `/private/var/herolte/autorun` firmado ad-hoc con `platform-application`):**
  - Nota de compilación local de `hero-run`: `sweet_amfi` exige firma ad-hoc con `platform-application: true` en `autorun`; sin firma `launchd` entra en pánico (`unexpected exec of non-platform binary: /private/var/herolte/autorun`).
  - En el arranque (`herolog_0391b_boot1.txt`): `HEROLTE PSCI: ver=0xffffffff cpu_off_feat=0xffffffff cpu_suspend_feat=0xffffffff` (EL3 es PSCI 0.1), `HEROLTE CPU: Apollo screen-off DVFS ready (1066 MHz @ 0x4e <-> 533 MHz @ 0x40)`, `pd-mfc`/`pd-isp1`/`pd-isp0` apagados (`status 0x170000`), `task_info:5422` limitado a 4 líneas.
  - En reposo con pantalla apagada (`com.apple.coreduetd` deshabilitado en `disabled.plist`, carga USB `+225 mA` a `battery reg 35.5 C`): `kernel_task` bajó de **`11–12%`** a **`2–4%`** (incluso a 533 MHz), el total en intervalos quietos bajó de **`47–54%`** a **`13–14%` de 800%** (con picos puntuales de `dasd 30%`), y el SoC bajó de **`57 °C` (`ΔT 23,9 °C` sobre batería `33,1 °C`)** a **`50 °C (big 47, little 50, GPU 48, ISP 50)` (`ΔT 14,5 °C` sobre batería `35,5 °C`, −39 % de autocalentamiento)**.
- **Deshabilitación de `dasd`/`sirittsd`, Apollo 650 mV y hotplug `PSCI CPU_OFF`/`ON` de Mongoose (`0392`–`0393`):**
  - `tools/herolte-disabled.list`: agrega `com.apple.dasd` y `com.apple.sirittsd`. Con `0392` (`46261787344`) y `com.apple.dasd` deshabilitado en reposo con pantalla apagada: `TOP 5s` bajó a **`10–15% of 800%`** (`wifid 3–4%`, `kernel_task 3–4%`, `big cluster busy min 0 mean 0 max 1%`) y el SoC bajó a **`49 °C (big 46, little 49, GPU 47, ISP 49)`** sobre `battery reg 39.1 C` cargando por USB a `+227 mA` (**`ΔT = 9,9 °C`**, −58 % frente a los `23,9 °C` iniciales).
  - `0392` (`ee57b00`) + `0393` (`1ac8453`, CI run `46266117994`): baja `heroapollo_mv` por defecto a `650 mV`, añade `SweetCPU::quiesceCPU()` (`PSCI CPU_OFF 0x84000002`), re-pinning de `HeroGPU` al despertar, `herolte_thread_unbind()` y habilita `ml_cpu_can_exit()` + `cpu_sleep_token = ARM_CPU_ON_SLEEP_PATH` en `cpu_sleep()` para apagar físicamente `cpu 4..7` al apagar la pantalla y reencenderlos con `processor_start()` al despertar.
  - **Verificado en vivo en `hero2lte` (`0393`, `0222213d…`, pantalla apagada + carga USB `4308 mV / +219 mA`):** `HEROLTE POWER: Mongoose cpu 4..7 off mask=0xf0 (PSCI CPU_OFF)`, `sysctl hw.ncpu = 8, hw.activecpu = 4`, `big cluster busy min 0 mean 0 max 0%, 0 ticks a sample`, `TOP 5s: all 10–15% of 800%` (`kernel_task 4%`, `wifid 3–4%`, con `coreduetd`/`dasd`/`sirittsd` ausentes), y el SoC bajó hasta **`46 °C (big 44, little 46, GPU 45, ISP 46; most 47)`** sobre `battery reg 34.5 C` (`ΔT = 11,5 °C`, −52 % frente a los `23,9 °C` iniciales de `0388`).
  - **Despertar verificado en vivo (`0393`):** al pulsar Power/Home y desbloquear, `processor_start()` (`PSCI CPU_ON`) devolvió `hw.activecpu = 8`, `HEROGPU` re-ancló `backboardd` y el panel/táctil volvieron sin pérdidas (`missed=0`, `~2,6 ms/cuadro`).
- **DVFS de BUS/INT en pantalla apagada (`dvfs_int lv14`), `ARMCLK_STOPCTRL`, `pd-mscl` y captura de ECT (`0394`, `16598dd`, CI run `46613070715`, boot `9056e23d…b25a`):**
  - Captura temprana de la tabla ECT de fábrica (`0xa0000000`, `65.580` bytes, `PARA 005r`, 9 bloques: `PLL`, `DVFS`, `MINLOCK`, `TIMING`, `ASV`, `GEN/PSCDC`, `THERMAL`, `BIN`, `MARGIN`) expuesta por `sysctl kern.herolte_ect` (y primeros 64 KiB del log de arranque en `kern.herolte_log_head`).
  - Sonda de arranque en vivo (`hero2lte`): `BUCK1(mif)=0x58` (`850 mV`), `BUCK4(int)=0x50` (`800 mV`), `BUCK5(dispcam)=0x38` (`650 mV`); `CMU_APOLLO ARMCLK_STOPCTRL 0x802 -> 0x803`; `pd-mscl` apagado (`0x170000`); `PMU apollo cpu0..3` (`opt=0x1010109` en cpu0, `0x10010101` en cpu1..3); `MCT g_tcon=0x100` corriendo.
  - **Verificado en vivo en `hero2lte` (pantalla apagada, `hw.activecpu=4`, USB `192.168.7.2` + Wi-Fi `192.168.1.88` SSH activos):** `HEROLTE BUS: screen-off dvfs_int lv14 active (vdd_int 0x50 -> 0x42)` (17 relojes `BUS0/1`/`IMEM`/`FSYS0/1`/`CAM1` al `lv[14]` `200 MHz` exacto de ECT + `BUCK4` `800 -> 712,5 mV`, dejando `IMEM_100=4` y `BUS0_PLL`/`PERIC`/`PERIS` intactos); transición en vivo `lv14 <-> boot` verificada por `sysctl kern.herolte_bus_dvfs=0/2`. El SoC bajó hasta **`42 °C (big 38, little 42, GPU 41, ISP 41; most 43)`** sobre `battery reg 29.6 C` (`TOP 5s: 11–15% of 800%`) y la carga USB subió a **`+455 mA` (`57% 3992 mV`)** frente a `+219 mA` en `0393`.
- **Apagado de núcleos Apollo `cpu 0..3` en reposo C2 vía `PSCI CPU_SUSPEND` (`0xc4000001`, `state_id=0x10000`) + MCT `L0..L3` (`0395`, `5677a9b`, CI run `46626908047`, boot `0bf4d484…1287`):**
  - `start.s`: protege con `cbnz x21` los bloques tempranos de framebuffer en `common_start` para que `resume_idle_cpu`/`start_cpu` no escriban en `0xe2a00000`.
  - `SweetCPU.cpp` + `osfmk/arm64/cpu.c` + `arm_init.c` + `sleh.c` + `pe_fiq.c`: instala incondicionalmente el trampolín `0x8fffe000`, configura `PMU APOLLO_CPU0..3_OPTION=0x10010109` + `DURATION0=0xffff033f`, arma temporizadores locales MCT `L0..L3` (`0x101c0300..0x600`, `13 MHz`, SPIs `117..120` en GIC-400) ya que `CNTV` pierde alimentación en C2, limpia `cpu_data_t`/`kpcb` a PoC, ejecuta `PMU LOCAL_PWR_CFG=0` + `SMC(0xc4000001, 0x10000, 0x8fffe000, cpu)` desde `cpu_idle()`, y en `arm_init_idle_cpu()` restaura PMU, detiene MCT, restaura GICv2 por CPU (`a5xelte_gic_cpu_restore`) y reprograma `CNTV_TVAL_EL0` con `ClearIdlePop(FALSE)`. Controlable en vivo por `kern.herolte_c2` (`1`=pantalla apagada por defecto, `2`=siempre), `kern.herolte_c2_mask` (`0xf`) y `kern.herolte_c2_min_us` (`750`).
  - **Verificado en vivo en `hero2lte` (todos los núcleos `cpu 0..3`, `valid=0xf mct_spis=0xf`, pantalla apagada + carga USB `76% 4106 mV / +458 mA`):** **`164.722` ciclos completos de apagado/reanudación en frío** (`res=53821/48920/36596/25385`, `early=199/200/175/158`, `rc=0`, **`91,6%–97,1%` de residencia C2** en los 4 núcleos Apollo, confirmados físicamente en PMU `pmu_off=0/191/240/252` con `APOLLO_CPU1..3_STATUS==0`), SSH por USB y Wi-Fi estables, y SoC en **`44 °C (big 42, little 44, GPU 43, ISP 44)`** sobre `battery reg 36.3 C` (**`ΔT = 7,7 °C`**, −68 % frente a los `23,9 °C` iniciales de `0388`); en prueba sostenida de 36 min (`alive 2160 s`) superó **`1.009.263` ciclos C2** manteniendo **`42 °C (big 38, little 42, GPU 40, ISP 41)`** sobre `36,3 °C` (**`ΔT = 5,7 °C`**, −76 %). Primera prueba de `0395` con `cpu 0` completó además `92.874` ciclos C2 (`671,5 s`) y despertó limpio a UI `60 Hz` (`missed=0`).
- **DVFS de memoria LPDDR4 MIF en pantalla apagada (`1794 <-> 936 / 528 MHz`, PSCDC + DMC/PHY 4 canales + `MIF_PLL` off + `BUCK1`) (`0396`, `2e75e02`, CI run `46672578967`, boot `e9efac66…78d`):**
  - Lee la clave DRAM en vivo desde PMU `0x105c09a8/9ac` (`dram_key=0x1052201`, tabla `TIMING 14x38` + `GEN/PSCDC 12x5` de la ECT capturada), programa los 4 canales DMC (`0x1080/90/a0/b0`), PHY (`0x1082/92/a2/b2`, con permutación de carriles en canales 1 y 2), DREXP (`0x1089/99/a9/b9`) y difusión `0x10520014`/`0x105240b8`/`0x10528000` (26 registros DMC + MR13/1/2/3/11/12/14/22 LPDDR4), mantiene Q-channel SMC (`CMU_MIF0..3 + 0xa08/1a08`) e inhibe C2 (`herolte_c2_inhibit`) + IRQ durante el secuenciador atómico PSCDC (`0x10571000..1030`, con media tasa `sw_freq/2000 = 468 / 264` en `0x10571004`), respeta el orden QoS de Samsung (MIF antes que INT al dormir, INT antes que MIF al despertar), apaga los 4 PLLs `MIF_PLL` de `3,588 GHz` (`0x10571088` + `0x10571080`) al pasar al reloj de conmutación (`528 MHz` en `BUS0_PLL/2`, `CCORE 336 MHz`, ODT OFF, `BUCK1 0x58 -> 0x3e` = `850 -> 687,5 mV`), y re-engancha `MIF_PLL` antes de volver a `1794 MHz @ 850 mV`. Activo por defecto (`heromif_dvfs=2`, `heromif_mhz=528`, ajustables en vivo por `sysctl kern.herolte_mif_dvfs` y `kern.herolte_mif_mhz`).
  - **Verificado en vivo en `hero2lte` (`0396d` `10b02cff…6efb` + `0396e` `e9efac66…78d`):**
    - Transiciones verificadas en vivo: `1794 -> 936 MHz @ 737,5 mV (0x46)` (`mif0_608=0x2000 top388=0x203000 top240=0x200000 phy0_b8=0x80000702 top1000=0`), `1794 -> 528 MHz @ 687,5 mV (0x3e)` (`mif0_608=0x2000 top388=0x200000 top240=0x202000 pll=0xcf0300`), y ida/vuelta `528 <-> 1794 MHz` con apagado y re-enganche de `MIF_PLL` (`pll=0xcf0300 <-> 0x80cf0300`).
    - **Reposo prolongado (~25 min en `0396d` a `528 MHz @ 687,5 mV` + `BUS lv14` + `C2` 4 núcleos + `Mongoose CPU_OFF`):** `697.731` ciclos C2 (`rc=0`, **95–98 % de residencia**), SoC **`42 °C (big 38, little 42, GPU 41, ISP 41; most 42)`** sobre `32,3 °C` (y `44 °C` / `big 41` sobre `37,0 °C`, `ΔT = 7,0 °C` recién arrancado con `MIF_PLL` apagado en `0396e`), consumo total en batería descargando `96% 4067 mV -299 mA` (~1,2 W con Wi-Fi + USB activos; `-342 mA` desenchufado tras 55 min, `SoC 39 °C` sobre `37,0 °C`); **despertar verificado en vivo** tras el reposo: restauró `MIF 1794 MHz @ 0x58`, `BUS boot`, `Mongoose cpu 4..7 online` (`hw.activecpu=8`) y UI `60 Hz` con `missed=0`.
- **Sueño profundo de periféricos en pantalla apagada: BCM4359 deep PS, PCIe ASPM L1/L1.2 L1SS, S6E3HF4 `SLEEP_IN` + DSIM ULPS + `DISP_PLL` off, `pd-cam0` y USB desenchufado (`0397`, `5f9ff6f`, CI run `46794620345`, boot `f1ae28e0…2702`):**
  - `bsd/dev/herolte_wifi.c` + `sweet_apple80211.c`: al pasar 3 s con pantalla apagada (`herowifi_ps=1`), aplica `bcn_li_dtim=3`, `pm2_sleep_ret=20`, `arpoe=1`, `arp_ol=0xf`, `ndoe=1`, `roam_off=1` en BCM4359 (restaurados al despertar), eleva el descanso de `hw_service` de `50 ms` a `250 ms` y bloquea escaneos de fondo `SCAN_REQ` con `EBUSY` mientras `en0` sigue asociada.
  - `bsd/dev/herolte_gpu.c`: activa PCIe ASPM L1 + L1.2 L1SS (`elbi+0x0c|=0x40000000`, `dbi+0x80=0x42`, `dbi+0x158|=0x200f`, `cfg+0xbc=0x142`, `cfg+0x248|=0xa0f`, `heropcie_l1ss=2`) en pantalla apagada y lo desactiva al despertar; añade sueño profundo al panel S6E3HF4 (`herodisp_sleep=3`: DCS `0x28` + `SLEEP_IN 0x10` + MIPI DSIM ULPS en `0x1390001c` verificado en `0x13900008 == 0x6f0` + apagado de `DISP_PLL` en `0x13ad0200/600/100`, con secuencia inversa y restauración de TE `0x35`/`0xed`/`0xb9` y AOR al despertar); apaga `pd-cam0` (`0x105c4020`, `heropd_cam=1`) en pantalla apagada y lo reenciende al despertar; corrige sondeo de PDs (`pd-aud 0x0c4`, `pd-disp0 0x084`).
  - `bsd/dev/herolte_battery.c` + `sweet_usb.c`: expone `herolte_usb_cable` y extiende el sondeo de `ud_thread` a `250 ms` cuando no hay cable USB conectado y la pantalla está apagada.
  - **Verificado en vivo en `hero2lte` (prueba continua de 8,5 horas en `0397b` `b1b7437e…802` + arranque automático con valores por defecto en `0397c` `f1ae28e0…2702`):**
    - `HEROLTE WIFI: screen-off deep PS (dtim3=0 pm2_20=0 arpoe=0 arpol=0 ndoe=0 roam=0)`, `HEROLTE PCIE: L1SS -> 2` confirmado en hardware en **`pcie 0x14` (`LTSSM_L1_IDLE`)** manteniendo `en0` activa (`5004` TX / `14195` RX, `0` perdidos en RX), `HEROLTE DISP: deep sleep mode=3 (slpin=1 ulps=1 pll_off=1 dsim08=0x6f0)`, `HEROLTE POWER: pd-cam0 -> off (status 0x170000)`.
    - **Consumo desenchufado medido en `HEROLOG1` (pantalla apagada, `in=0 no cable`, `alive 30720 s` = 8 h 32 min):** **`-193 mA` a `-248 mA`** (`~220 mA` promedio / **`~0,80–0,90 W`** totales, −36 % frente a `-342 mA` de `0396`, ~6,5 %/h ≈ **14–15 h** en reposo), **`SoC 37–39 °C (big 34, little 38, GPU 36, ISP 37)`**, **`8.955.662` ciclos C2** (`rc=0`, **95,5–99,3 % de residencia**). Despertó limpio tras 8,5 h y 3 ciclos completos de sueño/despertar a `hw.activecpu=8`, `mif 1794`, `bus boot`, `pcie 0x11` y UI `60 Hz` (`missed=0`).
- **Optimización completa del pipeline GPU/EAGL/display (60 fps sin recortes visuales), fin del tearing en zero-copy y arreglo de vibrancia/efectos en pantalla de bloqueo (`731c9d4`, `1b62ad7`, `6ba6cc8`, `5195ce1`; `mesa-ios` CI `46813542241`; `xnu` `0398`+`0399` CI `46815437774`, boot `e86630ae…ed2`):**
  - **Pantalla de bloqueo (bug claro/oscuro):**
    - Desensamblado en vivo de QuartzCore (`CA::OGL::SW::tex_vibrant_color_matrix` + `render_vibrant_color_matrix`) y sonda de `PBUIWallpaperStyleDescription` en `PaperBoardUI`: `eagl.c` (`vibrant_fragment`, `vibrant_copy_fragment`, `group_over_fragment`) forzaba `a = s.a * layer.a` con SourceOver fijo (destruyendo aclarados con `s.a` bajo e ignorando el modo replace/mix cuando `GL_BLEND` está desactivado). Corregido a la aritmética exacta `sa = clamp(s.a, 0., 1.); srgb = clamp(s.rgb * s.a, 0., 1.)` con `source_over` controlado por `GL_BLEND`.
    - `gpu/eagl/src/herosb.c`: `my_wallpaper_effect_cfg` inyectaba `UIBlurEffectStyleSystemChromeMaterial` (`10`) incluso para `wallpaperStyle == -1` (inválido) o `0..2` (`Normal`/`Hidden`/`Black`) y sobre estilos claros/oscuros. Corregido con `blur_style_for_wallpaper()` (Light `1` / Dark `2` / Chrome `10`) y guarda `style > 2`.
    - Verificado en hardware que `EXT_shader_framebuffer_fetch` en Panfrost Midgard es exacto al píxel (`RGBA=(100,25,30,255)`) en `GL_RGBA` y `GL_BGRA`.
  - **Eliminación del tearing y ritmo 60 Hz (`xnu` `0398` + `0399`):**
    - `SweetSurface.cpp` + `SweetFramebuffer.cpp` + `herolte_gpu.c`: agrega `sweet_surface_use_inc()`/`sweet_surface_use_dec()` (`state+0x18`, verificado en el código real de `IOSurfaceIsInUse`) mantenido sin ventana de carrera sobre `fZcPending` (desde `swap()`) → `fZcQueued` (en `0x74`) → `fZcScanout` (escaneando en `0xb74`), retirado al latchear TE en `vsyncFired()`/`swap()`; `notefe_zc_flip()` verifica el destino efectivo `(0x1c & 1) ? 0x74 : 0xb74`; calibración de `fLineTicks` movida a `vsyncFired()` (`HEROLTE FB: DECON 166 ticks/line (16344 us active)`); `sweetfb_cahz` cambiado de `120` a `60` Hz.
    - Verificado en vivo en `hero2lte`: CoreAnimation activa automáticamente el **3.er búfer ZC** (`0x95000000` junto a `0x94000000` y `0xa0000000` — triple buffering real) y `overwritten` cayó de `32–44` a **`0`**.
  - **Rendimiento GPU/CPU/IPC (`herodrm.c`, `hero_hw.c`, `osmesa_hero.inc`, `patch-mesa.py`, `eagl.c`, `HeroGPU.cpp`, `herolte_gpu.c`, `herolte_gl.c`):**
    - `herodrm.c` + `HeroGPU.cpp` + `herolte_gpu.c`: página de estado compartida kernel→usuario (`SEL_STATUS_PAGE`, `bo_poll` **`487/155 ms → 0/0,0 ms`**), `CreateBO+MapBO` combinado (`map` **`173/21,7 ms → 0/0,0 ms`**), `SEL_FREE_BATCH` (`394/55 ms → 16/22 ms` para 766 BOs), hilo `scrubThread` en Cortex-A53 `cpu 3` que pre-limpia BOs reciclados (~70–100 µs/BO), drenaje no bloqueante `herodrm_surface_clean()` (`bosync` **`213 ms → 0,0 ms`**), sincronización exacta `drmSyncobjExportSyncFile`/`ImportSyncFile` y `glFinishObjectAPPLE` por objeto, y canalización continua dual-slot `JS0 || JS1` (`hg_run_pipe_locked`, `pipe=2`, 1 trabajo/slot sin fallos `0x58`/MMU) con espera híbrida 120 µs + `JOB_IRQ` en A53 `cpu 1` (`20.080` IRQ, `0` timeouts).
    - `eagl.c` + `hero_hw.c` + `osmesa_hero.inc` + `patch-mesa.py`: sombreado y deduplicación de estado GL en `eagl.c` (elimina `glGet*`/`glIsEnabled`/`glGetVertexAttribiv`), FBOs espejo cacheados, importación zero-copy de IOSurfaces `RGBA8` (`surfacebo 37`), `mesa_glthread` habilitado vía `HERO_GLTHREAD=1` con `osmesa_set_background_context` y anclaje paralelo en 3 Mongoose (`backboardd render → cpu 4`, `SpringBoard → cpu 5`, `backboardd ca → cpu 6`).
    - `/private/var/herolte/gl.env` (`HERO_LOG_MAX=8000`, `HERO_GLTHREAD=1`, CRC Panfrost activo — `1,96 → 1,36 ms` en estático) y `/private/var/herolte/gl.args` (`glblit=0`, render directo en superficies ZC sin `glBlitFramebuffer` 1242×2208: −35 % submits, −18 % GPU, −34 MB RAM).
    - **Medido en vivo en `hero2lte` (`0398`/`0399`, `1242×2208 @3x` completo):** cuadros activos de 66–147 draws bajaron de `14–20 ms` a **`3,0–7,7 ms` CPU**; `avg_copy_us` bajo carga bajó de `15,9 ms (max 81,6 ms)` a **`7,8 ms (max 15,9 ms)`** con `overwritten=0`; en reposo de pantalla encendida (10 fps), `backboardd` bajó de `70–90%` a **`19%` CPU**, GPU **`2%`** (`106 ms / 5 s`, `1,93 ms/cuadro`), `SoC 55 °C` (`Mongoose down`, `2%` big busy), `0` fallos GPU y `0` crashes en `3.000+` cuadros. Benchmark en Mali-T880 confirmó además que mantener `all_highp` en `eagl.c` es 5 % más rápido que FP16 mezclado en Midgard (`6,60` vs `6,93 ms`).
- **Corrección definitiva de transición de fondo en pantalla de bloqueo, estabilidad sin glitches/crashes y optimización profunda CPU/GPU Panfrost (`fb310e4`..`f1188d6`; `xnu` `0400` CI `46860853597`, boot `6eb27fec…68`; `mesa-ios` CI `46865671022`):**
  - **Fondo de pantalla de bloqueo al desplegar (`gpu/eagl/src/herosb.c`):** el volcado en vivo de `SBCoverSheetWindow` y un cuadro a mitad del despliegue reveló que `panelWallpaperEffectView` (`var=0, opts=0x13`) y `panelFadeOutWallpaperEffectView` (`var=1, style<=2, opts=0x11`) recibían el `PBUIFakeBlurView` roto sin Metal, dejando solo visible el recorte central `PBUIPosterFloatingLayerReplica`. Enganchado `newFakeBlurViewForVariant:style:transformOptions:` para servir el `PBUIPortalReplicaEffectView` nativo (excluyendo `var=1` con `style > 2` o `opts == 0` para evitar ciclos `CAPortalLayer` en `CALayerGetSuperlayer` al abrir Ajustes). Confirmado en vivo en pantalla por el usuario (transición completa con desenfoque, Ajustes y Widgets estables).
  - **Estabilidad (0 glitches, 0 crashes, 0 tearing):**
    - `eagl.c`: restaurado puntero vivo `e->matrix` (CoreAnimation muta `*e->matrix` in-place antes de `glUseProgram(0)`), mantenido `glblit=1` (AFBC interno + blit por rectángulo sucio hacia los 3 búferes ZC) y CRC Panfrost activo (`PAN_MESA_DEBUG=nocrc` retirado, sin artefactos).
    - Deshabilitado `HERO_GLTHREAD=1` y retirada la marca `map_unsynchronized_thread_safe=true` en `hero_hw.c` tras simbolizar el `SIGABRT` en `panfrost_pool_cleanup+0x80` (`panfrost_ptr_map` no es thread-safe frente a `panfrost_batch_submit` en Panfrost). Añadido `_mesa_glthread_finish` a `OSMesaMakeCurrent`/`DestroyContext`/`SweetForgetSurface`.
    - Mantenido `kern.herolte_gpu_l2opt=0` y `kern.herolte_gpu_wa=0` tras verificar en vivo que omitir la invalidación L2 (`l2opt=2`) provoca `st1=0x58` al reutilizar BOs escritos por CPU y que `wa=1` (`0x8d`) produce `882` bytes de diferencia en la prueba bit-a-bit.
  - **Rendimiento GPU y CPU (`eagl.c`, `patch-mesa.py`, `xnu/patches/0400`):**
    - `eagl.c`: auto-scissor exacto por dibujo (`auto_scissor_compute` ±2 px sobre los vértices transformados, verificado `diffs = 0` sobre `10.969.344` bytes; en benchmark de 12 módulos backdrop **`35,82 ms → 15,99 ms`**, **2,24×** más rápido) con `hw_scissor` perezoso y deduplicación unificada `hw_set_*` (aprieta el **60–66 %** de los dibujos en vivo; Control Center `308 draws` bajó de `17,85 ms` a **`14,26 ms`**, promedio general **`9,5 → 5,65–6,65 ms`**, desplazamiento activo **`52,8–56,8 fps`**, `overwritten=0`).
    - `xnu 0400`: gobernador Mongoose por núcleo más ocupado (`max_core_pct` en lugar del promedio de 4 núcleos que dejaba Mongoose atascado a `728 MHz` 42 s/min cuando `backboardd` saturaba `cpu 4`), boost táctil `3 s` + despertar inmediato de Mali-T880 a `650 MHz`, y pool `HeroGPU` de `192` ranuras con ajuste por holgura de 12,5 % (`create` bajó de `400–800 BOs / 130–214 ms` a **`55 BOs / 20,0 ms`**).
    - `mesa` (`f1188d6`, CI `46865671022`): `ST_CONTEXT_FLAG_NO_ERROR` para GLES (`profile 0x36`), `panfrost_update_shader_variant` diferido a dibujo (`4–5× → 2×` por `glUseProgram`), `bo->ptr.cpu` persistente en caché de BOs, omisión de `MADVISE`/`clock_gettime` en BOs de pool `<= 64 KiB` y caché LRU acotada O(1) a 256 BOs / 10 s. Benchmark CPU puro (`300 draws / 25 FBOs`) bajó de **`11,59 ms` → `10,09 ms` (−13 %)** y arranque 30 cuadros de `3,92 ms` → **`2,17 ms`**.

## 2026-12-02 — hero2lte: plan y arranque por compartimentos de agentes/daemons deshabilitados

- **Plan (`docs/hero2lte-daemon-bringup-plan.md`, sin commit):** inventario completo de servicios suprimidos en el dispositivo vivo (`192.168.7.2`, iOS `16.7.16`, kernel `0400`) y mapa contra el hardware real del DTB #8 (`boot-stock.img`, `hw_rev=8`: `cs47l91`, `max98506`, `BCM4359C0`, `BCM4773` GNSS+SSP en `spi@14d30000`, `sec-nfc`, `ese_p3`, `vfsspi`, `Shannon 335` en `shmem@F0000000`).
- **Fase 0 — Higiene de `launchd` y herramientas:**
  - Respaldado `/System/Library/xpc/launchd.plist` en el teléfono como `/private/var/herolte/launchd.plist.orig` y el BOOT previo como `backup/hero2lte/boot-pre-bringup.img` (`sha256 b6a3eea1…`).
  - `gpu/eagl/test/hero-run.c` + `tools/herolte-disabled.list`: retirada la lista fija de 8 jobs en `disable_refused_jobs()` (incluido el obsoleto `com.apple.bluetoothd`) dejando `disabled.list` como única fuente con `disabled.managed` + `fsync()`/`sync()` para preservar claves stock/Nano y evitar pérdidas ante `SWRESET` (`twrp`), añadida guarda `btaudio.on` en `disable_bluetooth_audio()` y flags `--sync-disabled`, `--sync-btaudio`, `--haptics-probe`. Compilado con `iPhoneOS27.2.sdk` y firmado ad-hoc con `hero-run.entitlements`.
  - `tools/herolte-adt-ram-banks.py`: añadida opción `--zc` (`0x97000000..0xa0000000` y `0xa1000000..0xb1000000`, total `3258 MiB` coincidente con `hw.memsize=3416260608`).
  - Hallazgo en `herodiag`: `com.apple.driverkitd` (fuera de `heronoexec` y de `disabled.list`) caía cada `10 s` con `sig 9 (ns 1 code 0x7)`, explicando el churn constante de `xpcproxy` (`2–9%`). Agregado a `tools/herolte-disabled.list`: eliminado por completo en los arranques posteriores.
- **Compartimento 1 — Diagnóstico (`ReportCrash`, `analyticsd`, `aggregated`, `BOOT` con kernel `0400` de CI `46860853597`):**
  - `ReportCrash` activo (fuera de `heronoexec` y `disabled.list`): escribe reportes `.ips` completos en `/private/var/mobile/Library/Logs/CrashReporter/` (capturó `MailWidgetExtension` fallando en `EMDaemonInterface` por `maild` deshabilitado) y baja a `0,0%` CPU al terminar de simbolizar.
  - `analyticsd` activo: `0,0%` CPU en reposo (`_analyticsd`), carga su configuración sin crash.
  - `aggregated` activo con `herocap=aggregated:15`: procesa `TLC` / powerlog (`2–9%` activo, `0,6–24%` en ráfagas iniciales).
- **Compartimento 2 — Audio Bluetooth (`BTAudioHALPlugin.driver` + `xnu 0401`):**
  - Activado `/private/var/herolte/btaudio.on` y restaurado `/System/Library/Audio/Plug-Ins/HAL/BTAudioHALPlugin.driver`. Tras reiniciar `mediaserverd`, `NOTEFE BT` cursó 2 comandos HCI y `mediaserverd` se estabilizó en `0,0–1,0%` CPU (`bluetoothd` `0,0–0,3%`).
  - Al conectar auriculares `WH-CH520`, `bluetoothd` (UID `501`) moría repetidamente con `SIGSEGV` (`os_channel_get_fd(NULL)` en `AudioSkywalkServerPipe`, cola `com.apple.bluetooth.media`) porque `os_nexus_controller_register_provider()` devolvía `EPERM`: `kern.skywalk.priv_check=1` llamaba a `sweet_sandbox_priv_grant()` (`bsd/kern/sweet_amfi.c`), que sólo concedía `PRIV_WORK_INTERVAL` (`1008`) y rechazaba `PRIV_SKYWALK_REGISTER_USER_PIPE` (`12000`) pese al entitlement en `bluetoothd`. Validado primero en vivo con `kern.skywalk.priv_check=0` (los auriculares conectaron y emitieron audio A2DP, pero entrecortado por `Audio Queue full` en `bluetoothd` al quedar UART1 en `115200` baudios).
  - **Parche `xnu/patches/0401-herolte-skywalk-priv-and-bt-3mbps.patch`** (compilado y enlazado localmente en `artifacts/xnu-0401/` con `libfirehose_kernel.a` de `libdispatch-1415.140.2`, `0` instrucciones LSE, `backup/hero2lte/xnu-boot-0401.img` `sha256 022e7403…7f94`):
    - `sweet_amfi.c`: `sweet_sandbox_priv_grant()` verifica entitlements XML vía `sweet_amfi_query_boolean_with_proc()` para `PRIV_SKYWALK_*` (`12000..12011`), `PRIV_NET_*`, `PRIV_SYSTEM_OVERRIDE`, `PRIV_AUDIO_LATENCY`, `PRIV_PROC_CPUMON_OVERRIDE`, `PRIV_SETPRIORITY_DARWIN_ROLE` y `PRIV_PROC_UUID_POLICY`. Con `kern.skywalk.priv_check=1`, `com.apple.bluetooth.Pipe` y `utun` registran automáticamente al arranque.
    - `herolte_gl.c`: `notefe_bt_patch()` conmuta `BCM4359C0` (`0xfc18`) y Exynos UART1 (`132 MHz`) a **`3.000.000` baudios** (`UBRDIV 1, UFRACVAL 12`, verifica `0x1001` y `HCI_Reset` `0x0c03` — `HCI_Reset preserves baud`), expone `kern.notefe_bt_baud=3000000`, amplía `NBT_TXQ` a `64 KiB`, elimina `memmove` por paquete y `delay(20)` en RX vacío y drena RX durante esperas de FIFO TX.
  - **Verificado en vivo con `WH-CH520` en Safari (`0401`):** audio fluido sin cortes (`oslog_5s: a2dp_queue_full=0`), control de volumen funcional (AVRCP Absolute Volume + `bluetoothd` `3–6%` CPU), `NOTEFE BT: bridge: 2339325 bytes to the chip, 49692 to iOS, ... 0 lost, 0 resyncs`.
- **Compartimento 3 — Háptica y Micrófono (`Actuator` + `Codec` `/dev/hakios-mic` en `xnu 0402`):**
  - **Háptica (`Actuator`):** `MobileGestalt` reporta `DeviceSupportsClosedLoopHaptics=true` y `DeviceSupportsHaptics=true`; `CoreHaptics` (`CHHapticEngine`, pico `28490`) y `AudioServicesPlaySystemSound(4095)` (pico `17694`) escriben en `"Actuator"` hacia `/dev/hakios-haptic`. Confirmado físicamente por el usuario (vibración real al mantener pulsado un ícono en `SpringBoard`).
  - **Micrófono (`Codec` -> `/dev/hakios-mic`, `xnu/patches/0402-herolte-mic-hakios.patch`, `0` LSE, `backup/hero2lte/xnu-boot-0402.img` `sha256 2593dc15…4840`):**
    - Ingeniería inversa de `boot-stock.img` (`samsung-i2s`, `cs47l91`, `lucky_arizona`) + captura en vivo bajo TWRP (`artifacts/hw_dump/moon16_cap.txt`, `lin_cap` leyendo `/dev/snd/pcmC0D0c` tras `alab set`): identificó el bit de habilitación real de `MICVDD` en `0x0200` bit 0 (`0x0005`, no `0x0213`), el bit de silencio `IN1R_MUTE` (`0x0100`) y `IN_VU` (`0x0200`) en `0x0315` (`0x0282` para `IN1R Digital Volume = 130`), que `I2S0` en `TX+RX` (`I2SMOD` `TXR = 2 << 9` = `0xc0401400`) requiere alimentar `I2STXD` (`0x10`) mientras RX corre, y que `I2SFIC` (`+0x08`) `[6:0]` refleja TX FIFO (`fic08 == tx_n`), no RX FIFO.
    - `bsd/dev/herolte_gpu.c`: agrega nodo `cdevsw` `/dev/hakios-mic` (16-bit mono PCM 48 kHz no bloqueante compatible con `HakiosAudio.driver` `"Codec"`), configura `CS47L91` (`0x0200=5`, `0x0219=0x6d`, `0x021e=0x2223`, `0x0312=0x400`, `0x0314=0x8080`, `0x0315=0x0282`, `0x0300=1`, `0x0900=0x11`, `0x0ec0=3`, `0x0700/0x0708=0x60`, `0x0519=3`) solo mientras `/dev/hakios-mic` está abierto, activa `I2S0` TX+RX (`RXCHPAUSE` libre al abrir + pre-llenado 150 µs), alimenta `0` en `I2STXD` durante captura sin playback y drena `I2SRXD` (`+0x14`) exactamente al ritmo `48.000 Hz` (`due` del mismo reloj `26 MHz`).
    - **Verificado en vivo en `hero2lte` (`0402`):**
      - Loopback físico directo (`1000 Hz` `/dev/hakios-audio` → altavoz → micrófono inferior `IN1R` → `/dev/hakios-mic`): `46.127` muestras en `0,9642 s` (`47.841,8 Hz`, `1,5%` idénticas, pico `21.332`, tono reconstruido **`998,0 Hz`**, `0` perdidas, `0` FIFO full).
      - `AVAudioEngine` (con `NSMicrophoneUsageDescription` + TCC `kTCCServiceMicrophone`): `Record-only` `48000 Hz 1ch` `96.000` frames (`95.976` no-cero, pico `0,080`, `2,10/2,11 s` en `HakiosAudio`, pico `22.769`); `PlayAndRecord` `96.000` frames (`96.000` no-cero, `2,13/2,13 s`, `0` perdidas).
      - `AVAudioRecorder` AAC `.m4a` (`48000 Hz 1ch`, `AVAudioSessionModeMeasurement` con `1000 Hz` en `/dev/hakios-audio`): grabó archivo decodificable de `74.688` frames (`meter_avg -13,9 dB`, `meter_peak 9,9 dB`, pico decodificado `0,6648`, tono **`988,0 Hz`**).
- **Compartimento 9 (parcial TTS) & Compartimento 4 (`coreduetd`, `dasd`, `searchd`):**
  - `sirittsd` y `SiriTTSService.TrialProxy` desbloqueados en `disabled.list`; sonda `AVSpeechSynthesizer` detecta `63` voces, pero las AudioUnits `SiriTTSSynthesizerAU`, `KonaSynthesizer` y `MacinTalkAUSP` siguen rechazadas por el `herolte_noexec()` fijo de `0325` (`EPERM`, requiere compilación de kernel).
  - `coreduetd`, `dasd` y `searchd` activos (`BOOT` con `heronoexec=cloudd,homed` y `herocap=...,coreduetd:15,dasd:15,aggregated:15,searchd:20`, `sha256 2b5eba61…d83a`): `dasd` `0,2%` CPU (`Duet: deviceActivityLikelihood`), `coreduetd` atendiendo XPC `ContextStore`/`ClientContext` (`5–16%` tras arranque), `searchd` indexando bajo tope (`6–12%` tras arranque); `SoC 49 °C`, `Mongoose down`, `mif 528`, `pcie 0x14` con pantalla apagada.
- **Compartimento 7 Track A — `CommCenter-noncellular` (diagnosticado y revertido limpio):**
  - Restaurado temporalmente `com.apple.CommCenter-noncellular.plist` (+ `CommCenterMobileHelper`/`RootHelper`) en `/System/Library/xpc/launchd.plist`: atendió `CTServerConnection` y `kSCPropNetCommCenterAvailable` durante ~20 s y luego abortó repetidamente (`sig 6`, `std::terminate()` en cola `DesenseController` tras `Could not find %s service` y `SWEET Sandbox: CommCenter privilege 10003 denied`). Revertido `/System/Library/xpc/launchd.plist` desde `/private/var/herolte/launchd.plist.orig` para dejar el teléfono sin loop de crashes hasta añadir stub/hook de `DesenseController`.

## 2026-12-03 — hero2lte: endurecimiento completo de micrófono (`0402` + `HakiosAudio` + `libnotefecam`)

- **Kernel (`xnu/patches/0402-herolte-mic-hakios.patch`, `herolte_gpu.c`, compilado/enlazado localmente con `0` LSE, `xnu-boot-0402-v5.img` `sha256 f14fe86e…6111` en `BOOT`):**
  - **Acumulador exacto 48 kHz + RX FIFO:** reemplazado `last += due * 26M / 48k` (que descartaba cuadros cuando `due > 32`) por acumulador racional exacto en tercios (`26 MHz * 3 / 48 kHz = 1625`), añadido `CON_TXFIFO_FULL` y pre-cebado TX (`1536` cuadros / `12 ms`) para eliminar micro-underruns entre buffers de `1024` frames de CoreAudio, despertado con `TIMEOUT_URGENCY_SYS_CRITICAL` (`leeway = 0`) ante `0389`, y lectura mono directa `s_l` (sin sustituir cruces por cero por `s_r`).
  - **Pausa real de RX y arranque rápido:** verificado en `boot-stock.img` (`0x97fe6c` `rxctrl`) que `CON_RXCH_PAUSE` es el bit **5** (`1u << 5`, bit 6 es TX DMA pause); además se reemplazó el `hg_msleep(20000)` fijo en `heroaudio=3` por sondeo `herolte_apm_pmic_read(0x5a)` cada `250 ms` (audio listo en `~1–3 s` tras arranque) y handshake de parada `ha_mic_state`/`ha_mic_draining` + `ha_mic_read_mtx`.
  - **Rutas multi-mic y jack:** corregido `LHPF2` (`0x0ec4 = 3`, antes escribía `0x0ec0 = 0x000c`) habilitando el micrófono superior DMIC `IN3L` (`mode=5`, `0x021e = 0x2233`, `0x0320 = 0x9400`, `0x0908 = 0x14`) y modo dual `IN1R+IN3L` (`mode=6`), además de `sysctl kern.herolte_mic_gain` (defecto `130`), `kern.herolte_mic_jack` (lectura cruda `0x1881<<16 | 0x0293`), `mode=10` (`IN2L` + `MICBIAS1A` para headset) y `ioctl` `HAKIOS_MIC_SET_GAIN` / `HAKIOS_MIC_SET_SOURCE` (`'imic'`, `'tmic'`/`'fmic'`/`'smic'`, `'emic'`, `'ster'`). Nota sobre hardware SM-G935K (`moon16` + DTB): `IN1R` (inferior) e `IN3L` (superior) son DMICs poblados; `IN4R` (`mode=9`) no está poblado (`pico 21`).
- **HAL (`gpu/hakios-audio/audio_plugin.c` y `hakios.audio.h`):**
  - Sincronizados `"Speaker"`, `"Hawking"`, `"Actuator"` y `"Codec"` en el mismo dominio de reloj (`kAudioDevicePropertyClockDomain = 1`, `kAudioDeviceClockAlgorithmRaw`, `kAudioDevicePropertyClockIsStable = 1`, `TIMESTAMP_PERIOD = 12000` = `6.500.000` ticks exactos a `26 MHz` con `clock_anchor` compartido) para evitar el remuestreo/deriva de `VirtualAudio` (`±1–2%`) en `PlayAndRecord`.
  - Expuestas fuentes de micrófono `'imic'` (`"Bottom"`), `'fmic'` (`"Front"`), `'smic'` (`"Secondary"`) y `'tmic'` (`"Top"`) en `OBJECT_CODEC_SOURCE`, reenviando cambios al kernel vía `HAKIOS_MIC_SET_SOURCE`.
- **`CMCapture` (`gpu/camera/inject.c`, `libnotefecam.dylib`):**
  - Descubierta la causa del `bzero` de `~820 MB` y `SIGTRAP` en `-[BWGraph stop:]` dentro de `-[BWAudioSourceNode _generateSamples]` / `_createSampleBufferForTimestampedAudioBufferList:`: en reloj `26 MHz` (`numer=500, denom=13`), cuando `inTimeStamp->mHostTime` llega unos ticks antes de `_expectedNextHostTime` (p. ej. al pasar de `940` a `941` frames a `44,1 kHz`), `FigHostTimeToNanoseconds(uint64_t(-delta))` devuelve `+8,51e18 ns` positivos (bit 63 en 0, a diferencia de `24 MHz` donde queda negativo), disparando relleno de silencio gigante. Al activar `_silenceFramesFillingDisabled = 1` en `-[BWAudioSourceNode start:]` cuando existe `/dev/hakios-mic` y mantener `_generateSamples` activo, el flujo `CMCapture` entrega audio real continuo sin fallos.
- **Verificación en vivo en `hero2lte` (`v5` + `HakiosAudio` + `libnotefecam`):**
  - Loopback físico directo (`/dev/hakios-audio` → `/dev/hakios-mic`): `mode=0` (`IN1R`) `47.950,1 Hz` (`0,02%` ceros, pico `22.547`, **`1000,0 Hz`**); `mode=5` (`IN3L` superior) `47.956,5 Hz` (pico `21.527`, **`1000,0 Hz`**); `mode=6` (dual) `47.959,5 Hz` (pico `11.518`, **`1000,0 Hz`**); `mode=7` (`IN3L` bypass) **`1000,0 Hz`** (pico `32.768`).
  - `AVAudioPlayer + AVAudioEngine` duplex (`outputVolume=0.75`): `Bottom` **`1000,0 Hz`** (`pk=0,1812`, `0 reads short`), `Front` (`VideoRecording` -> `mode=5`) **`1000,1 Hz`** (`pk=0,7065`, `0 reads short`).
  - `AVAudioRecorder` AAC `.m4a` (`48000 Hz 1ch`): `99.264` frames, pico `2,7404`, **`1000,0 Hz`** (`0 reads short`, `0 lost`).
  - `AVCaptureAudioDataOutput` (`BWAudioSourceNode` a `44,1 kHz`): `91` buffers (`85.612` frames, `85.542` no-cero, **`999,9 Hz`**) sin crash. `Camera.app` vivo `5,48 s` con `263.404` frames (`252.798` no-cero, pico `24.401`, `0 reads short`).
  - `HEROLTE C2` pantalla apagada en reposo: `Big cluster 0%`, `Mongoose down`, `mif 528`, `SoC 46 °C`, `C2` activo en `cpu 0..3` (`ms=97698/102644/112167/122269`, delta `65–86%` con `dropbear`/USB activos).

## 2026-12-17 — hero2lte: backport selectivo de upstream (`0403` + Metal `HeroMetal` + caché de shaders Mesa)

- **Compilación local (sin CI):**
  - Kernel `0403` (`8690230`, `xnu/patches/0403-herolte-poweroff-paniclog-thermal-widgetcap-metal.patch`): apagado/reinicio real (`PS_HOLD` `+0x330c` bit 8, `SWRESET`, `REBOOT_MODE_CHARGING` `0x12345673` en cargador, WFI en `halt_all_cpus`), volcado síncrono de `HEROLOG1` en pánico/apagado (`herolte_log_flush_panic`), reporte de crash de `initproc` antes del pánico, guarda térmica `heroveryhot=96` (sólo A53) + `herocrit=105` °C (apagado tras 3 lecturas), tope de widgets `"Wid"`/`"Today"`, y propiedades `MetalPluginName=HeroMetal`/`MetalPluginClassName=HeroMetalDevice` en `IOAcceleratorES`. Enlazado localmente (`artifacts/xnu-0403/kernel.development.herolte`, `0` instrucciones LSE); `backup/hero2lte/xnu-boot-0403.img` (`18.292.752` B, `sha256 8de908e3…1436b`) flasheado sólo en `BOOT` y verificado por readback.
  - Mesa + AIR + Metal + EAGL (`a5b73ea`, `7467e9d`, compilado localmente en `106 s` en `artifacts/mesa-0403/`): `libOSMesa.8.dylib` con `-Dshader-cache=enabled` y optimizaciones RA Midgard (LCRA disperso, liveness en orden inverso, lista de vivos), `libhakiosair.dylib`, `libhakiosmetal.dylib` (adaptado a iOS 16: búsqueda dinámica de `MTLCommandQueueDescriptor` sin símbolo duro iOS 18+, reciclado seguro de buffers bajo `HERO_ASYNC=1` por defecto tras el fence GPU, diagnósticos `HERO_METAL_LOOK`/`HERO_METAL_FC` opcionales), `HeroMetal.bundle`, `heroapp.off`, `herodrm.trace`, `hero_log` primero en `libhakiosgl.dylib` y `install_metal_plugin()` en `hero-run`. Desplegado por SSH (`backup-0402` conservado en `/private/var/herolte/backup-0402`).
- **Verificación en vivo en `hero2lte` (SSH `192.168.7.2` + `herodiag`, sin reporte visual de pantalla aún):**
  - Arranque limpio en `0403`: USB Ethernet `ue0` + Wi-Fi BCM4359 + `backboardd` reiniciado sobre los nuevos `libOSMesa.8.dylib`/`libdrm.2.dylib`/`libheroeagl.dylib` (`stats 5.4 s: 1514 submits, GPU 450.4 ms (8%), submit calls 10.3 ms`, `bo_blk 0/0.0ms`, `overwritten=0`, `missed=0`) y sueño profundo en pantalla apagada intacto (`DISP mode=3 dsim08=0x6f0`, `Mongoose cpu 4..7 off`, `MIF 528 MHz`, `BUS lv14`, `PCIE L1SS -> 2`, `pd-cam0 off`).
  - **Caché de shaders Mesa en disco (`/private/var/mobile/Library/Caches/herolte-mesa`, `gl.env`):** `backboardd` creó `mesa_shader_cache_sf/e9911ca22bc13a2fac65ce934d9b9a73` (clave `LC_UUID` de Mach-O); en `hero_metal_test` (`CameraUI.framework/default.metallib` `ShutterLiquidVertex` + `ShutterLiquidFragment`), el tiempo de compilación bajó de **`0,55 s` → `0,07 s`** (`7,9×`) en la segunda ejecución.
  - **Metal real en iOS 16.7.16 sobre Mali-T880 (`hero_mtl_test` en `/private/var/herolte/metal.allow`):** `MTLCreateSystemDefaultDevice()` devolvió **`Mali-T880 (Panfrost) (Hakios)`** (`HakiosMetalDevice`) en `0,32–0,37 s` vía `IOAcceleratorES` → `HeroMetal.bundle` → `libhakiosmetal.dylib` → `libhakiosair.dylib`; prueba de búfer `4096 B` con `0 words wrong`; cargó `/System/Library/PrivateFrameworks/CameraUI.framework/default.metallib` (`2 functions`, `0,01 s`); `hero_metal_test` compiló y dibujó `ShutterLiquidVertex`+`ShutterLiquidFragment` sobre nuestra cola FIFO kernel por lotes (`caps=0x7`) en `3–4 ms` (`0` NaN, `0` fallos GPU).
  - **Apagado real + modo cargador offline (`0404` + `shim/herolte/xnu_boot.c`):**
    - Prueba en vivo de `Settings → Shut Down` en `0403` (`launchd.log.1`): `launchd` terminó en `3,13 s` (`reboot(RB_HALT)`), pero el kernel tardó varios minutos antes de bajar `PS_HOLD`, y en cargador S-Boot de `hero2lte` no tiene pantalla LPM propia (arranca `BOOT` con `androidboot.mode=charger` / `charging_mode=0x3031`; desensamblado `sec_power_off()` en `boot-stock.img` confirmó que `0x12345673` no existe en el kernel de stock y que `sec_power_off` limpia `INFORM2` antes de `PS_HOLD`).
    - Prueba instrumentada (`reboot(RB_HALT)` con `HEROLOG1` recuperado desde TWRP): confirmó apagado físico completo por `PS_HOLD` (`+8,0 s`, desmontaje HFS limpio de `/`, `nbusy=0`, `handlePlatformHaltRestart 0 ms`, `HEROLTE POWER: power off (PS_HOLD low)`), verificado físicamente apagado por el usuario.
    - `xnu/patches/0404-herolte-fast-clean-shutdown.patch` (compilado localmente, `0` LSE): agrega `herolte_shutdown_begin()` (detiene transiciones de sueño de `hg_power_thread` e inhibe Apollo C2 durante el apagado), limpia `INFORM2`/`INFORM3` antes de `PS_HOLD`, acorta `proc_shutdown` (`1 s`/`2 s` en vez de `3 s`/`10 s`), limita reintentos `EBUSY` de `vfs_unmountall` (`1+2+4=7 s` en vez de `63 s × 2`) y acorta `waitQuiet` en `IOPMrootDomain` de `30 s` a `2 s`.
    - `shim/herolte/xnu_boot.c` + `shim/fdt.c` + `shim/herolte/fbtext.c` (`xnu_boot.Image` `34.816` B): detecta `INFORM3 == 0x12345673`, `androidboot.mode=charger` o `charging_mode=0x3031` en `/chosen/bootargs` y entra en pantalla bare-metal de carga offline (1 núcleo, lee `MAX77854` `0x36`/`0x69` por `HSI2C_1`, mantiene carga activa, apaga OLED a negro puro a los `5 s`, toque Power/Home muestra `%`/`mV`/`mA`, mantener Power `1,5 s` arranca iOS, Vol+ entra a TWRP, desenchufar baja `PS_HOLD`).
    - `backup/hero2lte/xnu-boot-0404.img` (`18.298.896` B, `sha256 7735b302…b8cdef`) flasheado sólo en `BOOT`, verificado por readback y arrancado limpio a iOS 16.7.16 (`SSH` + `SpringBoard` + `backboardd` activos).
    - **Confirmado físicamente por el usuario en `hero2lte`:** apagado real desde iOS funcionando, al desenchufar y volver a enchufar muestra la pantalla bare-metal `OFFLINE CHARGING` (en vez de arrancar iOS) y desde ahí arranca limpio de vuelta a iOS 16.7.16 (`SpringBoard` + `backboardd` + SSH verificados).
  - **TrollStore 2.1.1 + `opa334/ldid` + Developer Mode nativo (`0405`–`0406`, `909b181`):**
    - `tools/install-app-to-root.py`, `tools/herolte-tune-ios-root.sh`, `.github/workflows/ios-root.yml`, `gpu/eagl/test/hero-run.c` y `tools/hero2lte-install-trollstore.sh`: preparan `TrollStore.tar`, `trollstorehelper` y `ldid` (`v2.1.5-procursus7-new`, todos verificados `arm64` plano sin FairPlay) en `/private/var/herolte/trollstore/` y los registran vía `trollstorehelper install-trollstore` + `install-ldid` para crear el `MCMAppContainer` real `com.opa334.TrollStore` (en `/Applications/`, `_trollStorePath()` devuelve `nil`).
    - `xnu/patches/0405-herolte-heroapp-bundle-apps.patch`: inyecta `libheroapp.dylib` también en apps bajo `/Bundle/Application/` (excluyendo las herramientas CLI `trollstorehelper`/`ldid`).
    - `xnu/patches/0406-herolte-amfi-developer-mode.patch`: arregla los crashes de `amfid` (`SIGSEGV` por ausencia de `IODeviceTree:/options` y `SIGABRT` por ausencia del servicio `AppleMobileFileIntegrity`) creando `/options` (`security-mode-change-enable = "true"` como `OSData`), registrando `AppleMobileFileIntegrity` + `AppleMobileFileIntegrityUserClient` (selectores `11`/`12`) y exponiendo `security.mac.amfi.developer_mode_status = 1` / `developer_mode_resolved = 1` (`uint64_t`).
    - **Verificado en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0406.img` `sha256 1fc8613f…3ff429`, `0` LSE, flasheado sólo en `BOOT`):**
      - `TrollStore.app` + `ldid` (`v2.1.5-procursus7-new`) instalados en `/private/var/containers/Bundle/Application/B4524594-…/TrollStore.app` (`trollstorehelper returning 0`).
      - `trollstorehelper check-dev-mode`: `{ armed = 1; status = 1; success = 1; }` (`rc = 0`, `0` crashes de `amfid`).
      - Sideload completo de `.ipa` `arm64` sin firmar (`HeroTSProbe.ipa`): firmado por `ldid` (`0`), bypass CoreTrust aplicado, instalado y registrado (`trollstorehelper returning 0`), ejecutado con `libheroapp.dylib` inyectada (`HeroTSProbe: libheroapp: CoreImage in software`, `HEROTSPROBE_RUNNING_OK`, salida `0`) y desinstalado limpio (`0`).
  - **AWDL (`awdl0`) + motor over-the-air en BCM4359 RSDB (`0407`):**
    - `xnu/patches/0407-herolte-awdl-airdrop.patch` + `tools/herolte-disabled.list` (`com.apple.wifip2pd` habilitado):
      - `bsd/kern/sweet_amfi.c`: `sandbox_check(getpid(), NULL, SANDBOX_FILTER_NONE)` devuelve `EPERM` para `wifip2pd` para que no salga con código `1` al arranque.
      - `iokit/Kernel/arm/SweetWLAN.cpp`, `bsd/dev/sweet_net.c`, `bsd/dev/hakios.net.h`: crea `awdl0` con `IFEF_AWDL_MASK`, `IFM_IEEE80211`, IPv6 link-local automático (`in6_domifattach`/`in6_ifattach_aliasreq`), `nd6_cache_lladdr()` (`hakios_awdl_peer_add`) para vecinos `IFEF_IPV6_ND6ALT` y servicio IOKit `HakiosAWDL` (`IO80211InterfaceRole="AirLink"`).
      - `bsd/dev/sweet_apple80211.c`: anuncia `APPLE80211_CAP_AWDL` (bit `32`), responde `COUNTRY_CODE` (`51`), crea `awdl0` en `VIRTUAL_IF_CREATE` (`94`, `role=6`) y atiende ioctls AWDL (`117`, `120`, `129`, `148`, `217`, `223`, `244`, `389`).
      - `bsd/dev/herolte_wifi.c`: hook Thumb-2 de `208` B en vivo sobre BCM4359 (`FWID 01-29bb5607`, tabla `0x16059c` → `0x18fd20`) que añade el ioctl `0x52415738` (`RAW8`) invocando `wlc_frame_get_mgmt` (`0x439e5`) + `wlc_sendmgmt` (`0x47309`) para inyectar tramas 802.11 Action (`0x00d0`) y QoS Data (`0x0088`, LLC `aa:aa:03:00:17:f2:08:00`, cabecera AWDL `03 04`) con BSSID `00:25:00:ff:94:73`; motor AWDL 1.0 completo en kernel (PSF/MIF verificados contra captura real iOS 16, elección de Master, sincronización de ventana AW y puente Ethernet ↔ 802.11). Controlado por `kern.herolte_awdl_enable` (por defecto `0` al arranque para no interferir con handshakes WPA2 de `en0` en 2.4 GHz; pausa automática de `wl1` durante escaneo/unión STA), `kern.herolte_awdl_ch`, `kern.herolte_awdl_direct` y `kern.herolte_awdl_stats`.
      - `bsd/dev/herolte_gl.c`: recorta `LE_Set_Event_Mask` (`0x2001`) a bits BT 4.2 (`0x000003ff`).
    - **Verificado en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0407.img` `sha256 65068250…3060c7`, `0` LSE, flasheado sólo en `BOOT`):**
      - `en0` auto-conecta limpio al arranque (`CONNECTED in 1541 ms`, IPv4 `10.31.1.190` en 2.4 GHz), `wifip2pd` activo y `awdl0` adjunto (`fe80::f81b:5eff:fe8a:5315`) con hook `RAW8` instalado (`0` traps).
      - Descubrimiento mutuo over-the-air verificado con iPhone real y MacBook (`Posted peer presence … on awdl0` y entrada permanente en `ndp -an` del MacBook; S7 Edge sincronizado al Master `metric=517`).
      - Tráfico IPv6 bidireccional over-the-air sobre 802.11 AWDL verificado en canal 6 (`MACBOOK RX` de UDPv6 enviados por el S7 Edge, `S7 EDGE RX REPLY` de `8` paquetes QoS Data `fc=8808` de vuelta desde el MacBook y `ECONNREFUSED` por TCPv6 RST).
    - **Pendiente para AirDrop nativo iPhone → S7 Edge:** traducción del VSC propietario Apple BLE Continuity Multi-Adv (`0xfce9` → HCI `0x2006`/`0x2008`/`0x200a` para emitir balizas AirDrop tipo `0x05`), recepción BLE `le02` para escaneo Continuity, ACK 802.11 por hardware en tramas unicast AWDL y publicación de eventos `KEV_IEEE80211` AWDL hacia `wifip2pd`/`mDNSResponder`.

## 2026-12-19 — hero2lte: carga in-OS MAX77854 endurecida (`0408`)

- **Causa raíz y parche (`xnu/patches/0408-herolte-charger.patch`, `herolte_battery.c` + `SweetBattery.cpp`, compilado y enlazado localmente en `artifacts/xnu-0408/kernel.development.herolte`, `0` instrucciones LSE):**
  - El intento original `0311` desplazaba el mapa de registros 7 bytes (`0xB0`/`0xB6`/`0xB9`); el `herolte_chg_poll()` de `0342`/`0407` aún cortaba el watchdog con `SoC >= 60 °C`, no desbloqueaba `CHGPROT` (`0xBD` bits 3:2) ni inicializaba `CNFG_00`/`01`/`02`/`03`/`04`/`12`, carecía de recuperación de fallas/WDT/recarga, backoff AICL (`CHG_INT_OK` bit 7) y restauración MUIC `CONTROL1=0x49`, y reportaba `25 °C` fijos en `SweetBattery`.
  - `0408` agrega `herolte_chg_init()`, desbloqueo `CHGPROT` + configuración Samsung (`WDTEN=1`, `CHG|BUCK` `0x15`, `FCHGTIME=0`, `CV=4,350 V`, `CC` `1500–2100 mA`, `CNFG_12` `CHGINSEL|CHG_EN`), pausa/reanudación térmica por termistor de batería (`45/42 °C`, `0/5 °C`, emergencia SoC `85/78 °C`), recuperación `CHG_EN` `0→CV→1`, backoff AICL (piso `500 mA`), restauración MUIC `0x25` `CONTROL1=0x49`, `sysctl kern.herolte_chg_status` bajo `fg_bus_mtx`, lectura de `FG_AVGCURRENT`, reporte de temperatura real de batería en `IOPMPowerSource` y sondeo `20 s` con alimentación externa / `30 s` en batería.
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0408.img` `18.343.952` B, `sha256 0624f578…ca67d2`, flasheado sólo en `BOOT` con readback SHA-256 verificado):**
  - Carga sostenida continua más allá del viejo corte de `128 s` hasta `~250 s` (`polls=8..13`, `kicks=9..14`, `rec=0`, `pause=0`): `soc=100% mv=4346..4350 ma=+120..+130 avg=+122..+130 bat=31.0C | ok=0xdf d0=0x60 d1=0x33 c0=0x15 c1=0x38 c2=0x6a c4=0x98 c6=0xc c9=0x2a c12=0x61 | muic=0x42/0x49 | aicl=1` (AICL ajustó 1 paso `0x2d → 0x2a` en puerto USB del Mac). `herodiag`: `NOTEFE CHG: in=3/0 ok=0xdf dtls=0x3 ... | wdt ok, charging (bat=31.0C SoC=43C kicks=12 rec=0)`.
  - `ioreg -rn SweetBattery`: `Temperature=3100`, `SweetBatteryTemperatureEstimated=No`, `ExternalConnected=Yes`, `IsCharging=Yes`, `Voltage=4349`, `Amperage=120`, `InstantAmperage=120`.
  - Regresión de bus `HSI2C_1` y sueño profundo `0389–0397`: `autorun --haptics-probe` (`CoreHaptics` + 3× vibración `4095`) completó sin errores `HEROLTE HAPTIC:` ni cortes de cargador/FG; pantalla apagada mantuvo `Mongoose down, bus low, mif 528, pcie 0x14`, `Big cluster 0%` y Apollo `C2` activo; Wi-Fi `CONNECTED in 1579 ms`, BT `0 lost, 0 resyncs`, `SpringBoard`/`backboardd`/`wifip2pd`/`bluetoothd`/`mediaserverd` activos.
  - **Desconexión/reconexión física de cable USB verificada en vivo (`2026-12-19`, sin reinicio):** tras desconectar y volver a conectar físicamente el cable USB (`ue0` `192.168.7.2` ↔ `en10` `192.168.7.1`), `SWEET USB: bus reset (re-armed)` → `address 5` → `ECM endpoints configured` reconectó SSH limpio (`ue0 rx 801 tx 1049`); tras el breve paso por batería (`SWEET BATTERY: 100% 4329mV -40mA`), MAX77854 + MUIC recuperaron carga automáticamente (`NOTEFE CHG: in=3/0 ok=0xdf dtls=0x3 bat=3 byp=0 c0=0x15 c2=0x6a c4=0x98 c6=0xc c9=0x2a c12=0x61 | wdt ok, charging (bat=34.2C SoC=63C kicks=22 rec=0)`), sostenido en `kern.herolte_chg_status` (`polls=25→35`, `kicks=26→36`, `rec=0`, `aicl=1`, `pause=0`, `soc=100% mv=4347 ma=64 avg=56 bat=34.2C | muic=0x42/0x49`) y `ioreg -rn SweetBattery` (`ExternalConnected=Yes`, `IsCharging=Yes`, `Voltage=4347`, `Amperage=62`, `Temperature=3420`, `SweetBatteryTemperatureEstimated=No`).

## 2026-12-19 — hero2lte: decodificador hardware de video Exynos 8890 MFC v10 (`0409`)

- **Parche y usuarios (`xnu/patches/0409-herolte-mfc-v10-decoder.patch`, `gpu/mfc/`, `gpu/eagl/src/heroapp.c`, compilado/enlazado localmente en `artifacts/xnu-0409/kernel.development.herolte` sobre `0408`, `0` instrucciones LSE en kernel, `mfc-test` y `libheromfc.dylib`):**
  - Nuevo driver `bsd/dev/herolte_mfc.c` + `bsd/sys/herolte_mfc.h` exponiendo `/dev/hakios-mfc` con gestión bajo demanda de `pd-mfc` (`0x105c4180`, guarda de 3 líneas en `herolte_gpu.c` para no apagarlo durante un `open()` activo), configuración de `CMU_TOP`/`CMU_MFC`/`SYSREG_MFC`, bypass de ambos SysMMUs (`0x15200000`/`0x15220000`), pool DMA WC de `128 MiB` en `0xd6000000..0xde000000` (sin cambios de ADT ni boot-args) y carga de `/private/var/herolte/mfc_fw.bin` (`778.268` B).
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0409.img` `18.378.768` B, `sha256 6b446a2d…f918caf`, flasheado sólo en `BOOT` con readback SHA-256 verificado):**
  - En reposo tras arranque: `kern.herolte_mfc_power: 0` (`pd=0x170000`, `HEROLTE POWER: pd-mfc powered off`).
  - `/private/var/herolte/bin/mfc-test --selftest` (`rc=0`, **`SELFTEST PASS`**):
    - `INFO fw=0x45181218 (18-12-18 E) hw=0xa01 pd=0x3000f pool=0xd6000000 (128 MiB)`, `SysMMU v0x60040024/0x60040024 ctrl 0x3/0x3->0`.
    - **H.264**: `6/6 shown, 6/6 exact ffmpeg CRC in 16.26 ms` (todos los cuadros bit-exactos, `nz_y=25339..25343/25344`, `nz_uv=12671..12672/12672`).
    - **HEVC**: `6/6 shown, 6/6 exact ffmpeg CRC in 16.01 ms` (`6/6` bit-exactos, `nz_y=25344/25344`, `nz_uv=12672/12672`).
    - `after close #1 pd-mfc=0x0 (OFF OK)`.
    - **H.264-reopen**: `6/6 shown, 6/6 exact ffmpeg CRC in 10.24 ms`; `after close #2 pd-mfc=0x0 (OFF OK)`.
    - Estado final: `kern.herolte_mfc_power: 0`, `kern.herolte_mfc_status: pd=0x170000 active=0 fw=0x45181218 hw=0xa01 opens=2 up=2 down=2 frames=18 errs=0 pool=0xd6000000/128M`.
  - Regresiones: `SpringBoard`/`backboardd`/`wifip2pd`/`bluetoothd`/`mediaserverd`/`thermalmonitord` activos, `Mongoose cpu 4..7 off`, `pd-mfc`/`pd-cam0` apagados en reposo.

## 2026-12-19 — hero2lte: sensores térmicos TMU HID y hub SSP BCM4774/SPI1 Etapa 1 (`0410`)

- **Parche y herramienta (`xnu/patches/0410-herolte-sensors-tmu-bcm4773.patch`, `tools/herolte-ssp-ctl.c`, compilado/enlazado localmente en `artifacts/xnu-0410/kernel.development.herolte` sobre `0409`, `0` instrucciones LSE en kernel y `herolte-ssp-ctl`):**
  - `bsd/dev/herolte_sensors.c` + `iokit/Kernel/arm/hid/SweetHIDSensors.cpp`: expone `20` servicios `IOHIDEventService` térmicos bajo demanda sin hilos de sondeo (`TG0B`, `PMGR SOC Die Temp Sensor0..3` + `Avg:`/`Max:`, `PMU tdev1..5`, `tcal`, `tjunc`), driver Exynos SPI1 (`0x14d30000`) + transporte SSI/BBD/SSP + `/dev/herolte-ssp`, y `6` nubs HID de movimiento/entorno (`AppleSPUAccel`, `AppleSPUGyro`, `AppleSPUALS`, `AppleSPUProx` con `Placement=1` requerido por `backboardd`, `AppleSPUCompass`, `AppleSPUPressure`) con suspensión en pantalla apagada (`susp=1 mreq=0`).
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0410.img` `18.448.400` B, `sha256 cf8961bc…73687f2`, flasheado sólo en `BOOT` con readback SHA-256 verificado):**
  - Estabilidad sin crashes (`>140 s`): `backboardd` (pid `57`), `SpringBoard` (pid `27`), `thermalmonitord` (pid `54`, `0` errores `no HID services`), `wifip2pd`, `bluetoothd`, `mediaserverd` estables sin reinicios.
  - `kern.herolte_tmu`: lecturas reales calibradas (`big=46.4 little=50.0 gpu=48.5 isp=49.0 batt=36.8 mask=0xf`).
  - `/private/var/herolte/bin/herolte-ssp-ctl hid` (tras inyección `accel`+`ALS`): `Total IOHID services: 29`, **`Summary: thermal_ok=20 motion_env_ok=6`** (`AppleSPUAccel=(0.000, -1.000, 0.000) g`, `AppleSPUALS lux=400`, `AppleSPUPressure=101.325 kPa`, temperaturas TMU/`TG0B` en vivo).
  - `/private/var/herolte/bin/herolte-ssp-ctl probe` (diagnóstico para Etapa 2 FW BCM4774): `Initial: gps_pwr=0 host_req=0 mcu_req=0 mcu_resp=1 spi_st=0`, `After reset+MCU_REQ=1: gps_pwr=1 host_req=0 mcu_req=1 mcu_resp=1`, `Raw SSI READ(2) reply: 00 00`, `Autobaud[4] w=16 host_req=0 mcu_resp=1 -> 0 bytes`.
  - Sueño profundo y regresiones acumuladas (`0408` + `0409` + `0410`): pantalla apagada con `kern.herolte_sensors_state: susp=1 mreq=0 err=0`, `Mongoose down, bus low, mif 528, pcie 0x14`, `Big cluster 0%`, Apollo `C2` activo; cargador `0408` activo (`ma=+131 avg=+140 mv=4347 kicks=9 rec=0`), MFC `0409` apagado (`kern.herolte_mfc_power: 0`), Wi-Fi `CONNECTED in 1585 ms`, BT `0 lost, 0 resyncs`.

## 2026-12-19 — hero2lte: BLE Continuity Multi-Adv/0xfce9, AWDL RSDB HW ACK y eventos `KEV_IEEE80211` (`0411`)

- **Parche (`xnu/patches/0411-herolte-airdrop-ble-ack-kev.patch`, `herolte_gl.c` + `herolte_wifi.c` + `sweet_apple80211.c` + `sweet_net.c` + `hakios.net.h`, compilado/enlazado localmente en `artifacts/xnu-0411/kernel.development.herolte` sobre `0410`, `0` instrucciones LSE):**
  - `herolte_gl.c`: intercepta `0xfce9` localmente (evitando filtrado APCF incompatible en BCM4359 para mantener `le02`), traduce Multi-Adv Apple Broadcom `0xfd48..0xfd4e` (8 ranuras, prioridad AirDrop `0x05`) a HCI BT 4.2 estándar (`0x2005`/`0x2006`/`0x2008`/`0x200a` con pausa en pantalla apagada) y agrega autoprueba `kern.herolte_bt_madv_test=1` (baliza AirDrop `0x05` de `5 s`).
  - `herolte_wifi.c`: sube `wl1` (`p2p_ifadd` + `cur_etheraddr(ifidx=1, awdl.mac)`, `mac_rc=0`) sólo cuando `en0` ya está conectado (`>= 3 s`, `en0_ch != 0`), elimina consultas `ifidx=1` con `wl1` caído (sin `dngl_finddev`) y agrega `kern.herolte_awdl_ack` / `kern.herolte_awdl_auto`.
  - `sweet_apple80211.c` + `sweet_net.c`: corrige `APPLE80211_IOC_AWDL_OPER_MODE` (`217`), atiende ioctls AWDL y publica `KEV_DL_AWDL_UNRESTRICTED` + eventos `KEV_IEEE80211_CLASS` (`M_DRIVER_AVAILABLE`, `M_LINK_CHANGED`, `M_AWDL_SYNC_STATE_CHANGED`, `M_AWDL_CHAN_SEQ_CHANGED`, `M_PEER_PRESENCE`, `M_PEER_CACHE_CONTROL`) hacia `wifip2pd`/`mDNSResponder`.
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0411.img` `18.466.832` B, `sha256 706fc4ca…7d3ce27`, flasheado sólo en `BOOT` con readback SHA-256 verificado, acumulado `0408`+`0409`+`0410`+`0411`):**
  - `en0` auto-conectó limpio en `1899 ms` (`22:0b:8b:f4:6f:b3, -66 dBm`) sin interferencia ni rebote `UP/DOWN` de `wl1`; `HEROLTE AWDL: RSDB wl1 (ifidx=1) UP ch=44 (cs=0xe12a) en0_ch=1 mac=e2:01:f9:35:d6:aa hw=e2:01:f9:35:d6:aa mac_rc=0`.
  - BLE Continuity y Multi-Adv: `kern.herolte_bt_madv_test=1` completó **`NOTEFE BT MADV: test AirDrop beacon finished (ok=3 err=0)`**; `NOTEFE BT: bridge: ... 0 lost, 0 resyncs (fce9=146 madv ops=4/0/0/0/0/0/2 ok=4 err=0 airdrop=1 scan=9/9 stdadv=1)`, `le02:18`, sin `0xfce9` ni `0xfd48..0xfd4e` rechazados por el chip.
  - AWDL + `KEV_IEEE80211` + descubrimiento mutuo con MacBook: `HEROLTE AWDL: discovered peer 7e:d8:30:c6:55:f0 (subtype=0x3 len=1041)`, `synced to Master ... metric=528`, **`apple80211[awdl0]: KEV peer presence 7e:d8:30:c6:55:f0 present=1`**; `ndp -an` en el MacBook registró **`fe80::e001:f9ff:fe35:d6aa%awdl0 awdl0 permanent R`**; `HEROLTE AWDL HW: wl0/wl1 cnt=0 (txctl=3890 -> 5309, txerr=0)`, `0` errores `dngl_finddev`. (Prueba visual interactiva de Share Sheet AirDrop con pantalla desbloqueada pendiente de acción humana opcional.)
  - Estabilidad y regresiones acumuladas: `0` crashes (`SpringBoard`/`backboardd`/`thermalmonitord`/`sharingd`/`mDNSResponder`/`wifip2pd`/`mediaserverd`/`bluetoothd`), sueño profundo pantalla apagada intacto (`SoC 45 C`, `Mongoose down, bus low, mif 528, pcie 0x14`, Apollo `C2` activo), `0408` cargador (`ma=+84 mv=4349 kicks=9`), `0409` MFC (`pd-mfc=0`), `0410` sensores (`mask=0xf susp=1 clients=0x3f`).

## 2026-12-19 — hero2lte: arranque real BCM4774 por SPI1 y sensores físicos en vivo (`0412`)

- **Parche y herramienta (`xnu/patches/0412-herolte-sensors-stage2-spi1-bcm4774.patch`, `tools/herolte-ssp-ctl.c`, compilado/enlazado localmente en `artifacts/xnu-0412/kernel.development.herolte` sobre `0411`, `0` instrucciones LSE en kernel y `herolte-ssp-ctl`):**
  - Corrige relojes SPI1 reales en `CMU_PERIC1` (`PCLK_SPI1` bit `19`, `SCLK_SPI1` `0x844` bit `0`, `MUX_SCLK_SPI1_USER` `0x208` bit `12`) y divisor `2,0 MHz` en `CMU_TOP` (`0x338`/`0x498`/`0x944`) para ROM BCM4774; corrige protocolo BBD (TX RPC `0x20` vs RX `0x21`, auto-ACK y `SYNC_CONFIRM`) e implementa `boot-fw` exacto de `lhd` (`16×0x80 AutoBaud` → `StartRemoteSync` → `558` RPCs de `bcm4774_fw.bin` → `StartService(0x00800001)` → re-sync), parseo Samsung `0x37` (`MSG2AP_INST_BYPASS_DATA`) + IDs `hero2lte` y drenado `HEROLTE_SSP_IOC_POLL` sin romper `susp=1 mreq=0`.
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0412.img` `18.466.832` B, `sha256 5572e6aa…8cf4263`, flasheado sólo en `BOOT` con readback SHA-256 verificado, acumulado `0408`–`0412`):**
  - `/tmp/herolte-ssp-ctl boot-fw /private/var/herolte/bcm4774_fw.bin`: `RemoteSync[1] rx=18 B (sync_confirm=1)`, `558 RPCs (510462 B, 140 replies) + StartService(0x00800001)`, `post-boot RemoteSync rx=933 B`, **`chipid=0x55`**, `bbd=104 → 169`, `ssp=90 → 154`, **`crc_err=0`**, `ssi_err=0`.
  - Lecturas físicas reales sin `inject` (`herolte-ssp-ctl hid` + `kern.herolte_sensors_state`):
    - **Acelerómetro físico**: `LIVE accel=(-128,179,-4110)` en reposo plano (`~4096 LSB/g` en Z) y `acc=-2930,-25,-3607` al inclinar el teléfono (`AppleSPUAccel` en vivo).
    - **Giroscopio físico**: `LIVE gyro=(-109000,-54000,-16000)` → `(-22032,25032,-29392)` (nota de ajuste pendiente: escala actual divide de menos y `AppleSPUAccel` usa `8192` en vez de `4096 LSB/g`).
    - **Brújula física (`AppleSPUCompass`)**: `compass=(-18.56, 1.38, 64.69) uT` (`~67 µT`).
    - **Barómetro físico (`AppleSPUPressure`)**: `pressure=101.253 kPa` (presión atmosférica real).
    - **Proximidad (`AppleSPUProx`)**: `LIVE prox det=0 raw=0`.
  - Estabilidad y regresiones acumuladas (`0408`–`0412`): `0` crashes (`backboardd` pid `57`, `SpringBoard` pid `27`, `thermalmonitord` pid `54`, `wifip2pd`, `bluetoothd`, `mediaserverd`), `en0` `CONNECTED in 1574 ms`, `0408` cargador (`kicks=10 rec=0`), `0409` MFC (`pd-mfc=0`), `susp=1 mreq=0` observado con pantalla apagada.

## 2026-12-19 — hero2lte: calibración física, streaming continuo y auto-arranque BCM4774 (`0413`)

- **Parche y `hero-run` (`xnu/patches/0413-herolte-sensors-polish.patch`, `gpu/eagl/test/hero-run.c`, compilado/enlazado localmente en `artifacts/xnu-0413/` sobre `0412`, `0` instrucciones LSE en kernel, `herolte-ssp-ctl` y `hero-run`):**
  - Escala física real en `herolte_sensors.c`: acelerómetro `4096 LSB/g` (`* 16`), giroscopio `s32` en `udps` (`1.000.000 = 1 dps`, sin truncado `int16_t`), comandos `SSP_CMD_AP_STATUS_RESUME` (`0xD3`) y `SUSPEND` (`0xD4`) corregidos + drenado multi-chunk mientras la pantalla está encendida (manteniendo `susp=1 mreq=0` con pantalla apagada), registro `LIVE` por tipo de sensor incluyendo `LIGHT=9`, y arranque automático no bloqueante (`sensors_start` en `hero-run.c` → `/private/var/herolte/bin/herolte-ssp-ctl boot-fw /private/var/herolte/bcm4774_fw.bin`).
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0413.img` `18.466.832` B, `sha256 03d318cf…a29dc5`, flasheado sólo en `BOOT` con readback SHA-256 verificado, acumulado `0408`–`0413`):**
  - Auto-arranque sin comandos manuales: `hero-run: sensors boot-fw: pid 136 status 0`, `chipid=0x55`, streaming continuo en pantalla encendida a `>33 pkt/s` (`bbd=48 → 150 → 254 → 333`, `ssp=34 → 136 → 240 → 319`, `crc=0`, `err=0`).
  - Unidades físicas reales en `IOHIDEventService` (`herolte-ssp-ctl hid`, `Summary: thermal_ok=20 motion_env_ok=6`, sin `inject`):
    - **`AppleSPUAccel`**: `(-0.099, -0.051, 1.002) g` (`|g| = 1,008 g`).
    - **`AppleSPUGyro`**: `(0.058, -0.110, 0.016) dps` en reposo.
    - **`AppleSPUCompass`**: `(-11.12, 10.94, 43.06) uT`.
    - **`AppleSPUPressure`**: `101.226 kPa`.
    - **`AppleSPUProx` / `AppleSPUALS`**: `LIVE prox det=0 raw=0`, `LIVE light lux=0 rgbw=(0,0,0,0)`.
  - Pantalla apagada (`>65 s`) y regresiones acumuladas (`0408`–`0413`): `susp=1 mreq=0` con **`0` transacciones SPI** durante los `65 s` (`ssi=2243/834`, `bbd=333`, `ssp=319` fijos), `SoC 47 C` (`Mongoose down, bus low, mif 528, pcie 0x14`), Apollo `C2` activo, `0` crashes (`backboardd`/`SpringBoard`/`thermalmonitord`/`wifip2pd`/`bluetoothd`/`mediaserverd`), `0408` cargador (`ma=+56 avg=+73 mv=4347 kicks=11 rec=0`), `0409` MFC (`pd-mfc=0`), `0411` Wi-Fi `CONNECTED in 1552 ms` y BT `0 lost, 0 resyncs`.

## 2026-12-19 — hero2lte: RSDB AWDL concurrente en hardware, SplitRX MTU 1500 B, TCPv6 bidireccional y BLE Continuity (`0414`)

- **Parche (`xnu/patches/0414-herolte-airdrop-live.patch`, `herolte_wifi.c` + `herolte_gl.c` + `sweet_apple80211.c` + `sweet_net.c`, compilado/enlazado localmente en `artifacts/xnu-0414/kernel.development.herolte` sobre `0413`, `0` instrucciones LSE):**
  - **BCM4359 RSDB concurrente real en ambos núcleos (`wlc0` + `wlc1`):** cambia `country` inicial `GB/0` → `US/0` al arranque (habilitando TX activo en canal `149` 80 MHz `0xe09b`), fija modo RSDB estático `0x01` (`wlc_rsdb_change_mode(wlc0, 1)` vía extensión `0x574c4331`), clona el `bsscfg` `ifidx=1` de `p2p_ifadd` al núcleo opuesto (`wlc_rsdb_bsscfg_clone`, `CLON rc=0`) sin tocar `en0`, aplica parche de `10` B en `dngl_setifindex()` (`0x162c9e..0x162ca7`, `dngl_rx=1`) para enrutar RX monitor de `wlc1` a `rx_ifidx=1` en vez de descartarlo, fija `qtxpower=127` en `wl1` y añade TLV `0x14` Sync Tree + corrección de elección/sincronización (`d=1` estable) y respuesta inmediata en ranura social de canal `6`.
  - **Fix SplitRX `118 B` → MTU completo `1500 B`:** el diagnóstico en vivo aisló un corte exacto al byte en tramas 802.11 Data RX (`ping6 -s 28` = `76 B` IPv6 / `118 B` 802.11 pasaba `2/2`, `-s 29` = `77 B` y TCPv6 SYN `84 B` caían `100%` en `ip6_input` por `SplitRX` mode 2 `0xa4 = 164 B − 42 B rxoffset − 4 B FCS = 118 B` en `pktpool_shared_rxlfrag` / `pciedev->max_rx_hdr_len`). `herolte_wifi_firmware()` sube ambos límites en RAM TCM antes de soltar CR4 de `0xa4` (`164 B`) a `0x680` (`1664 B × 48` paquetes vía stub de `8` B en `0x18ff00`, guarda exacta de bytes originales).
  - **Interfaz `awdl0` + BLE Continuity:** maneja `SIOCSIFLLADDR` en `sweet_net.c` (sincronizando la MAC rotada de `wifip2pd` con `wl1` y el motor AWDL), republica `KEV_DL_AWDL_UNRESTRICTED`, corrige `APPLE80211_IOC_AWDL_OPER_MODE` (`120`/`217`) y en `herolte_gl.c` intercepta `0xfd47` (Apple BLE Continuity/FindMy scan) además de mantener Multi-Adv `0xfd48..0xfd4e` y `0xfce9` limpios.
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0414.img` `18.171.920` B, `sha256 b576d10b…15936439`, flasheado sólo en `BOOT` con readback SHA-256 verificado, acumulado `0408`–`0414`, SIN `kern.herolte_awdl_direct`):**
  - **SplitRX + `en0` concurrente:** `HEROLTE WIFI: SplitRX rxlfrag raised 0xa4 -> 0x680 (1664 B x 48, full 1500 B MTU)`, `country US set=0 active=US/0`, `BCM4359 RAW8 TX hook installed (470 B @ 0x18fd20, dngl_rx=1)`, `WLC1 QURY rc=0 ... rsdb=0x81->0x1(mode=0)`, `CLON if1 rc=0`. Probado en ambas combinaciones de banda RSDB sin pérdida en `en0` (`dropped: 0 out, 0 in`): `en0` 2.4 GHz ch 1 (`0x1001`) + `wl1` 5 GHz ch 149 (`0xe09b`, `10/10` `ping6` `0.0%` loss, `0` DUP, MacBook `5GRSSI -51`, `0` `no overlap slots`, `0` `txNoAck`) y `en0` 5 GHz ch 48 (`0xd030`, `1007` TX / `888` RX, `0` drops) + `wl1` 2.4 GHz ch 6 (`0x1006`, `d=1`, `metric=528`, MacBook `ndp -an` `fe80::102b:aeff:fe96:a05c%awdl0 permanent R`).
  - **MTU 1500 B + UDPv6 + TCPv6 real sobre `awdl0` RSDB concurrente:**
    - `ping6` sobre `awdl0` (`wl1` ch 6, `en0` ch 48): `-s 29` (`77 B`) **`3/3` (`0.0%` loss)**, `-s 64` (`112 B`) **`3/3` (`0.0%` loss)**, `-s 500` (`548 B`) `2/3`, **`-s 1400` (`1448 B` IPv6 / `1490 B` 802.11) `2/2` (`0.0%` loss)**, `tx err=0` (`tx data=43`).
    - mDNS RX sin truncar: `HEROLTE AWDL RX DATA #1..#6 sa=7e:d8:30:c6:55:f0 et=86dd len=85 nh=17` (UDP `5353` completo).
    - UDPv6 `200 B`: `S7_UDP200_RX: n=200 err=0` (recibido íntegro en S7 Edge; UDPv6 corto `9 B` `1/1` ida y vuelta `MAC_UDP_0 → S7_UDP_REPLY`).
    - **TCPv6 bidireccional real MacBook → S7 Edge (`[::]:18770`, `SO_RECV_ANYIF` + `IPV6_BOUND_IF`):** handshake 3-way + transferencia completa verificada **`MAC_TO_S7_TCPV6_OK in 1403.7ms: b'S7_RSDB_OK:MACBOOK_AWDL_TCPV6_V11'`** (`S7_TCP_SRV_RX: MACBOOK_AWDL_TCPV6_V11`).
  - **BLE Continuity + sueño profundo + regresiones acumuladas (`0408`–`0414`):**
    - `kern.herolte_bt_madv_test=1`: **`NOTEFE BT MADV: test AirDrop beacon finished (ok=3 err=0)`**; `0xfd47` interceptado (`refused: fd98:1 fce2:29 fdd1:1 fd81:2`, `0 lost, 0 resyncs`, `le02:35`).
    - Apagado limpio `HEROLTE AWDL: RSDB wl1 (ifidx=1) DOWN` y sueño profundo en pantalla apagada intacto (`Mongoose down, bus low, mif 528, pcie 0x14, screen off`, `HEROLTE C2: ent=11664 res=11346 ms=29255..37107 pmu_off=0/10/24/26`, `governor: low 60000 ms; big cluster busy 0%`), `0408` cargador (`polls=14 kicks=15 rec=0`, pausa térmica `pause=1` a `43.1C` con `soc=100%`), `0409` MFC (`pd=0x170000 active=0 errs=0`), `0413` SSP (`hw_ready=1 mode=2 ssi_err=0 crc_err=0 chipid=0x55`) y los `9` daemons clave vivos sin crashes.
    - *(Prueba interactiva final de descubrimiento AirDrop `_airdrop._tcp` en Finder/Share Sheet requiere desbloqueo manual de pantalla + activar AirDrop «Todos durante 10 minutos» tras reinicio, ya que iOS vuelve a «Sólo contactos» al reiniciar.)*

## 2026-12-19 — hero2lte: Estabilidad y velocidad AirDrop/AWDL en carga sostenida (`0415`)

- **Diagnóstico en vivo del fallo a mitad de transferencia en `0414` (prueba real iPhone `b2:72:16:a9:36:e1` → `hero2lte` `fe80::102b:aeff:fe96:a05c%awdl0:8770`, descubrimiento y aceptación en `AirDropAlertUI` exitosos):**
  - El log unificado del propio teléfono (`Persist/00000000000001ab.tracev3` + `herodiag` + `kern.herolte_awdl_stats=2`) capturó **`161` fallos consecutivos de heap TCM del firmware BCM4359 en `5,8 s`** (`000797.554..000803.378`: `msgbuf_proto_pkt_header_push: PKTGET pkt size 1920 + headroom 16 failed`), `tx err=27` (`wl1 txerr=27`), `Error Domain=NSCocoaErrorDomain Code=4099 "Connection invalidated to streaming unzip service."` y `NSURLErrorDomain Code=-1001 "The request timed out."` (con `0` crashes en `CrashReporter`).
  - Además, un `en0_ch=48` obsoleto dejó a **`wl0` (`0x1001`, 2.4 GHz ch 1) y `wl1` (`0x1006`, 2.4 GHz ch 6) ambos en 2.4 GHz**, provocando `~20 dB` de atenuación TX (`Rssi:-71 < edgeRssi`, expulsión de NDP en MacBook) y `5× wlc_bmac_coex_flush_a2dp_buffers: BT still active`.
- **Parche (`xnu/patches/0415-herolte-airdrop-throughput-stability.patch`, sólo `bsd/dev/herolte_wifi.c`, `+263/-63`, compilado y enlazado localmente en `artifacts/xnu-0415/kernel.development.herolte` sobre `0414`, `0` instrucciones LSE fuera de `_K256`):**
  - **Reequilibrio de heap TCM (`+55,7 KB` libres):** reduce los pools TX sobredimensionados (`pktpool_shared_lfrag` `0x86 → 0x40`, `resv_pool` `0x7a → 0x18` y `0xa114 → 0x2400` con guarda exacta de bytes) manteniendo `rxlfrag 0x680 × 48` (MTU `1500 B`), duplica el anillo RX host `HW_RX_COUNT 64 → 128`, agrupa doorbells `hw_rx_post` cada 16 paquetes y usa copia DMA de 32 bits.
  - **Selección real de banda RSDB:** `awdl_refresh_en0_ch_locked()` consulta el `chanspec` vivo de `wl0` (`WLC_GET_VAR("chanspec")`) al levantar `wl1`, en reconexión y cada `2 s` en reposo para evitar colisiones de banda por `en0_ch` obsoleto.
  - **MTU TX `1500 B` + ruta rápida de throughput:** sube el cuerpo máximo de `RAW8` `1490 → 1536` (`0x5d2 → 0x600`) y `hw_ioctl_if` `in_len 1518 → 2048`; añade sondeo rápido `25 µs` (hasta `2 ms`) en `hw_ioctl_if()` antes de `IOSleep(5)`; añade override `5g_rate`/`2g_rate` sólo en `wlc1` (`kern.herolte_awdl_rate=-1` auto `0x6c` 54M OFDM en 5 GHz / `0x48` 36M OFDM en 2.4 GHz); amplía `AWDL_TXQ_SLOTS 32 → 128` y `AWDL_RXQ_SLOTS 32 → 256` con drenado por ráfagas guiado por eventos + protección de `hw_sta_scan()` (`EBUSY` durante `15 s` tras tráfico AWDL activo) + deduplicación de reintentos 802.11.
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0415.img` `18.173.968` B, `sha256 dae27f96…cc7343a`, flasheado sólo en `BOOT` con readback SHA-256 100%, acumulado `0408`–`0415`):**
  - **Marcadores de arranque:** `HEROLTE WIFI: SplitRX rxlfrag raised 0xa4 -> 0x680 (1664 B x 48, full 1500 B MTU, heap_rebal=1)`, `128 rx buffers posted (the firmware takes up to 511)`, `RSDB wl1 (ifidx=1) UP ch=6 ... rate=0x48(0) en0_live=48(5G)` / `ch=149 ... rate=0x6c(0) en0_live=48(5G)`.
  - **Benchmarks TCPv6 sostenidos `>= 5 MB` sobre `awdl0` (`SO_RECV_ANYIF` + `SO_AWDL_UNRESTRICTED`, checksum verificado, `en0` activo en ch 48 `0xd030` con `dropped: 0 out, 0 in`, `0` fallos `PKTGET` en `28 MB` transferidos):**
    - **5 GHz ch 149 (`rate=0x6c`, 54M OFDM):** `ping6` `-s 56`/`-s 500`/`-s 1400` **`3/3` (`0.0%` loss, mín `8,8`–`12,2 ms`)**; **MacBook → S7 `5 MB` (`5.242.880 B`):** `6,309 s` = **`811,5 KB/s` (`6,34 Mbps`)** (`conn=178,2 ms`, checksum `0x27cfd200` OK); **S7 → MacBook `5 MB`:** `6,815 s` = **`751,3 KB/s` (`5,87 Mbps`)** (`conn=7,9 ms`, OK); **ráfaga concurrente de 4 flujos (`2R+2S × 1 MB = 4 MB`):** `4/4` OK en `11,232 s` = **`364,7 KB/s` (`2,85 Mbps`)** agregados; `tx err=0`, `qdrop=0/0`, `trunc=0` en los `10 MB` de flujo único.
    - **Comparativa A/B `5g_rate` en ch 149 (`2 MB` c/u):** `rate=0` → MacBook → S7 `683,5 KB/s` (`5,34 Mbps`), S7 → MacBook `292,2 KB/s` (`2,28 Mbps`); `rate=0x6c` → **`811,5 KB/s` (+1,19× RX)** y **`751,3 KB/s` (+2,57× TX)**.
    - **RSDB dual-band automático (`en0` 5 GHz ch 48 + `wl1` 2.4 GHz ch 6, `rate=0x48`):** **MacBook → S7 `5 MB`:** `43,054 s` = **`118,9 KB/s` (`0,93 Mbps`)** (checksum OK, 0 cuelgues en 43 s continuos); **S7 → MacBook `5 MB`:** `29,409 s` = **`174,1 KB/s` (`1,36 Mbps`)** (OK).
  - **BLE Continuity + sueño profundo + regresiones acumuladas (`0408`–`0415`):**
    - `kern.herolte_bt_madv_test=1`: **`NOTEFE BT MADV: test AirDrop beacon finished (ok=3 err=0)`**, `0 lost, 0 resyncs`, `le02:37`.
    - Apagado limpio `RSDB wl1 (ifidx=1) DOWN` (`wl1 DOWN`), sueño profundo intacto (`SoC 47 C`, `Mongoose down, bus low, mif 528, pcie 0x14, screen off`, `HEROLTE C2: pmu_off=0/264/394/490`, `governor: low 60000 ms; big cluster busy 0%`), `0408` cargador (`polls=44 kicks=45 rec=0 pause=1` a `42,6 C`/`100%`), `0409` MFC (`pd=0x170000 active=0 errs=0`), `0413` SSP (`hw_ready=1 mode=2 ssi_err=0 crc_err=0 chipid=0x55`) y los `9` daemons clave vivos sin crashes.

## 2026-12-19 — hero2lte: AirDrop/AWDL ch 149 automático, VHT MCS3 80 MHz, `txpwr` +16 dB y `'R8BT'` por lotes (`0416`)

- **Parche (`xnu/patches/0416-herolte-airdrop-vht-batch-ch149.patch`, `800` líneas, `sha256 c02d7311…e7377281`, sólo `bsd/dev/herolte_wifi.c`, compilado y enlazado localmente en `artifacts/xnu-0416/kernel.development.herolte` sobre `0415`, `0` instrucciones LSE fuera de `_K256`):**
  - **Canal 5 GHz `149` (`0xe09b`) automático en RSDB:** `awdl_pick_wl1_ch_locked()` elige `ch=149` siempre que `en0` esté desconectado, en 2.4 GHz o en 5 GHz UNII-1/2 (`ch 36..132`, `|en0_ch - 149| > 12`), reservando el fallback a `ch=6` únicamente cuando `en0` opera en UNII-3 (`136..165`) o por `kern.herolte_awdl_ch=6`. `hw_sta_scan()` devuelve `EBUSY` mientras `en0` está conectado y hay peers o tráfico AWDL activo (`< 15 s`), evitando cortes de `wl1` en medio del descubrimiento.
  - **TX VHT MCS3 1SS 80 MHz (`0x42030013`) + override `WL_TXPWR_OVERRIDE` en `wl1` (`kern.herolte_awdl_txpwr=72` = `18,0 dBm`):** las pruebas A/B en silicio aislaron dos hechos clave: (1) emitir el TLV `0x11` VHT Capabilities provoca que `AppleBCMWLAN` del MacBook cambie a tramas VHT/A-MPDU que `wl1` en `monitor=2` no puede confirmar (colgando `MacBook → S7` al 100%), por lo que `kern.herolte_awdl_vht=1` (por defecto) mantiene el TLV `0x07` probado de `0415` sin TLV `0x11` (`vht=2` opt-in experimental) y activa TX `0x42030013` (`WL_RSPEC_OVERRIDE_RATE | VHT MCS3 1SS 80M = 117M`, fallback automático a `0x6c`); (2) cualquier `5g_rate != 0` en dual-5G bajaba `5GRSSI` en `-10 dB` (`-55 → -67..-68 dBm`, expulsión `edgeRssi` del MacBook a los `12,5 s`), resuelto aplicando `qtxpower = 0x80000000 | qdbm` sólo en `wl1` (`qtx=0x7f->0x80000048(0) tmax=72/0`, dentro de `maxp5ga1=78`, sin tocar `en0`).
  - **Ioctl por lotes `'R8BT'` (`0x52384254`) + coalescencia de ACKs TCPv6 + aborto rápido `MSG_GEN_STATUS`:** extiende el hook Thumb-2 (`596 B @ 0x18fd20..0x18ff74`) con `'R8BT'`, autocalibra el límite de entrada (`2036 → 1560 B`) ante `MSG_GEN_STATUS` (`status 3`) en microsegundos sin bloqueos de `2 s`, amplía `AWDL_TXQ_SLOTS 128 → 256` y fusiona en sitio ACKs TCPv6 puros estrictamente crecientes (`ackc=`, `batch=` en `kern.herolte_awdl_stats=2`).
- **Verificación en vivo en `hero2lte` (`backup/hero2lte/xnu-boot-0416.img` `18.173.968` B, `sha256 ec71f6a9…0fc7984`, flasheado sólo en `BOOT` con readback SHA-256 100%, acumulado `0408`–`0416`):**
  - **Marcadores de arranque y selección automática `ch=149` (cero override `awdl_ch`, `en0` activo en 5 GHz `ch=48` `0xd030` con `dropped: 0 out, 0 in`):**
    - `HEROLTE WIFI: SplitRX rxlfrag raised 0xa4 -> 0x680 (1664 B x 48, full 1500 B MTU, heap_rebal=1)`, `BCM4359 RAW8 TX hook installed (596 B @ 0x18fd20, dngl_rx=1)`, `CONNECTED in 1472 ms: 22:0b:8b:f4:6f:b3, -68 dBm (cs=0xd030 freq=5240)`.
    - `RSDB wl1 (ifidx=1) UP ch=149 (cs=0xe09b got=0xe09b ... cc=US/0 qtx=0x7f->0x80000048(0) tmax=72/0 chn=1/1 btc=1 vht=1 rate=0x42030013(0)) en0_live=48(5G)`.
    - Descubrimiento en MacBook: `0,32–0,68 s` (`fe80::98d8:86ff:fee7:bbf7%awdl0 permanent R`), **`0` errores `actionFrameReport`**, **`0` `no overlap slots`**, **`0` `No Action frames`**, `ping6` `-s 56`/`-s 500`/`-s 1400` **`3/3` (`0.0%` loss, mín `7,7`–`11,6 ms`)**.
  - **Estabilidad `5GRSSI` y benchmarks TCPv6 sostenidos (`42+ MB` transferidos con valores por defecto `vht=1, txpwr=72, rate=0x42030013`, programación MacBook `7/16` = `43,75%` slots, `0` fallos `PKTGET`, `en0` `dropped: 0 out, 0 in`):**
    - **`5GRSSI` sostenido:** **`-51 dBm` constante** durante `44+ s` continuos (`24 MB`) y `> 2 min` acumulados (`+16` a `+19 dB` sobre `0415` `-67..-70 dBm`), **`0` expulsiones `edgeRssi`** incluso en transferencias sostenidas `> 19 s`.
    - **MacBook → S7 `5 MB` (`5.242.880 B`):** `7,346 s` = **`697,0 KB/s` (`5,69 Mbps`)** (`conn=22,8 ms`, checksum `0x27d80000` OK; `811,7 KB/s` en A/B `3 MB` sobre `7/16` slots = `1.855 KB/s` normalizados al `100%` de tiempo de aire vs `1.180 KB/s` en `0415`).
    - **S7 → MacBook `5 MB`:** `10,380 s` = **`493,2 KB/s`** (`conn=7,4 ms`, OK).
    - **S7 → MacBook `10 MB` sostenidos (`19,2 s` continuos, prueba anti-`edgeRssi`):** `18,877 s` = **`542,4 KB/s`** (`csum=0x4fb00000` OK, `5GRSSI = -51 dBm` estable de principio a fin).
    - **Ráfaga concurrente de 4 flujos (`2R+2S × 1 MB = 4 MB`):** **`4/4` OK en `5,627 s` = `727,9 KB/s` (`5,96 Mbps`)** (**`2,00×`** sobre `0415` `364,7 KB/s` en `11,232 s`, usando menos slots `7/16` vs `11/16`).
    - **Comparativa A/B `vht=0` vs `vht=1` (`3 MB` c/u, `txpwr=72`, mismos `7/16` slots):** `vht=0` (`0x6c`) → Mac→S7 `369,5 KB/s`, S7→Mac `581,0 KB/s`; `vht=1` (`0x42030013`) → Mac→S7 **`811,7 KB/s` (+2,20×)**, S7→Mac **`581,2 KB/s`**. Acumulado final `42+ MB`: `batch=363`, `ackc=6190`, `rx_qdrop=0`, `0` `PKTGET`, `R8BT len=2036 -> clamped limit=1560` autocalibrado en `1` evento sin bloqueos.
  - **BLE Continuity + sueño profundo + regresiones acumuladas (`0408`–`0416`):**
    - `kern.herolte_bt_madv_test=1`: **`NOTEFE BT MADV: test AirDrop beacon finished (ok=3 err=0)`**, `0 lost, 0 resyncs`, `fce9=145`, `airdrop=1`.
    - Apagado limpio `HEROLTE AWDL: RSDB wl1 (ifidx=1) DOWN` (`wl1 DOWN`), sueño profundo en pantalla apagada intacto (`SoC 45 C`, `Mongoose down, bus low, mif 528, pcie 0x14, screen off`, `HEROLTE C2: pmu_off=0/108/138/157`, `governor: low 60000 ms; big cluster busy 0%`), `0408` cargador (`soc=100% mv=4347 ma=49 bat=34.8C polls=19 kicks=20 rec=0`), `0409` MFC (`kern.herolte_mfc_power: 0`, `pd=0x170000 active=0 errs=0`), `0413` SSP (`hw=1 mode=2 susp=1 mreq=0 err=0 crc=0 id=0x55`) y los `9` daemons clave vivos con `0` crashes (`2026-12-19`).









