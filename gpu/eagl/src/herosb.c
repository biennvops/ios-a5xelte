/*
 * libherosb.dylib, in SpringBoard (boot-arg herosb=1, bsd/dev/herolte_gl.c): PosterBoard has no poster providers on this
 * root, so the wallpaper windows stay black. The picture of the drop zone goes into them, and behind the home screen.
 * DROP_DIR wallpaper.off turns it off.
 */
#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>

#define DROP_DIR "/private/var/herolte/"
#define VIEW_TAG 0x48455230

typedef struct { double x, y, w, h; } rect_t;

extern void herodrm_log(const char *format, ...);

static void
sb_uncaught(id exception)
{
   id name = ((id (*)(id, SEL))objc_msgSend)(exception, sel_registerName("name"));
   id reason = ((id (*)(id, SEL))objc_msgSend)(exception, sel_registerName("reason"));
   id nstr = name ? ((id (*)(id, SEL))objc_msgSend)(name, sel_registerName("description")) : nil;
   id rstr = reason ? ((id (*)(id, SEL))objc_msgSend)(reason, sel_registerName("description")) : nil;
   const char *ntext = nstr ? ((const char *(*)(id, SEL))objc_msgSend)(nstr, sel_registerName("UTF8String")) : NULL;
   const char *rtext = rstr ? ((const char *(*)(id, SEL))objc_msgSend)(rstr, sel_registerName("UTF8String")) : NULL;
   herodrm_log("SpringBoard: uncaught %s: %s", ntext ? ntext : "(none)", rtext ? rtext : "(none)");
}

static id
nsstring(const char *text)
{
   return ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"),
      sel_registerName("stringWithUTF8String:"), text);
}

static id
send0(id target, const char *selector)
{
   return ((id (*)(id, SEL))objc_msgSend)(target, sel_registerName(selector));
}

static id picture;
static bool gestures_on;
static int status_bar_kept, status_bar_asked, status_bar_replaced;
static unsigned rounds;

static void
give_picture(id window, bool behind_all)
{
   if (((id (*)(id, SEL, long))objc_msgSend)(window, sel_registerName("viewWithTag:"), VIEW_TAG))
      return;
   id view = ((id (*)(id, SEL, id))objc_msgSend)(send0((id)objc_getClass("UIImageView"), "alloc"),
      sel_registerName("initWithImage:"), picture);
   rect_t bounds = ((rect_t (*)(id, SEL))objc_msgSend)(window, sel_registerName("bounds"));
   ((void (*)(id, SEL, rect_t))objc_msgSend)(view, sel_registerName("setFrame:"), bounds);
   ((void (*)(id, SEL, long))objc_msgSend)(view, sel_registerName("setContentMode:"), 2);          /* aspect fill */
   ((void (*)(id, SEL, unsigned long))objc_msgSend)(view, sel_registerName("setAutoresizingMask:"), 18);
   ((void (*)(id, SEL, long))objc_msgSend)(view, sel_registerName("setTag:"), VIEW_TAG);
   ((void (*)(id, SEL, BOOL))objc_msgSend)(view, sel_registerName("setUserInteractionEnabled:"), NO);
   if (behind_all)
      ((void (*)(id, SEL, id, long))objc_msgSend)(window, sel_registerName("insertSubview:atIndex:"), view, 0);
   else
      ((void (*)(id, SEL, id))objc_msgSend)(window, sel_registerName("addSubview:"), view);
   herodrm_log("herosb: picture in %s, %.0f x %.0f", object_getClassName(window), bounds.w, bounds.h);
}

static void
fix_dock_platter(id platter)
{
   if (!platter) return;
   herodrm_log("herosb: fixing dock platter: %s", object_getClassName(platter));
   id layer = send0(platter, "layer");
   if (layer) {
      Class color_cls = objc_getClass("UIColor");
      if (color_cls) {
         id color = ((id (*)(id, SEL, double, double))objc_msgSend)((id)color_cls,
            sel_registerName("colorWithWhite:alpha:"), 1.0, 0.35);
         id cgColor = send0(color, "CGColor");
         if (cgColor) {
            ((void (*)(id, SEL, id))objc_msgSend)(layer, sel_registerName("setBackgroundColor:"), cgColor);
            ((void (*)(id, SEL, double))objc_msgSend)(layer, sel_registerName("setCornerRadius:"), 26.0);
            ((void (*)(id, SEL, BOOL))objc_msgSend)(layer, sel_registerName("setMasksToBounds:"), YES);
         }
      }
      id sublayers = send0(layer, "sublayers");
      size_t nlay = sublayers ? (size_t)send0(sublayers, "count") : 0;
      for (size_t i = 0; i < nlay; i++) {
         id slay = ((id (*)(id, SEL, size_t))objc_msgSend)(sublayers, sel_registerName("objectAtIndex:"), i);
         const char *lcls = object_getClassName(slay);
         if (strstr(lcls, "Backdrop") || strstr(lcls, "Material") || strstr(lcls, "Filter")) {
            ((void (*)(id, SEL, BOOL))objc_msgSend)(slay, sel_registerName("setHidden:"), YES);
            ((void (*)(id, SEL, float))objc_msgSend)(slay, sel_registerName("setOpacity:"), 0.0f);
         }
      }
   }
   id subviews = send0(platter, "subviews");
   size_t nsub = subviews ? (size_t)send0(subviews, "count") : 0;
   for (size_t i = 0; i < nsub; i++) {
      id sub = ((id (*)(id, SEL, size_t))objc_msgSend)(subviews, sel_registerName("objectAtIndex:"), i);
      const char *scls = object_getClassName(sub);
      if (strstr(scls, "Material") || strstr(scls, "Backdrop") || strstr(scls, "VisualEffect")) {
         ((void (*)(id, SEL, BOOL))objc_msgSend)(sub, sel_registerName("setHidden:"), YES);
         ((void (*)(id, SEL, double))objc_msgSend)(sub, sel_registerName("setAlpha:"), 0.0);
      }
   }
}

static void
fix_dock_views(id view)
{
   if (!view) return;
   const char *cls = object_getClassName(view);
   if (strstr(cls, "DockView") || strstr(cls, "SBDock") || strstr(cls, "SBFloatingDock")) {
      SEL bgSel = sel_registerName("backgroundView");
      if (class_respondsToSelector(object_getClass(view), bgSel)) {
         id bg = send0(view, "backgroundView");
         if (bg) fix_dock_platter(bg);
      }
   }
   if (strstr(cls, "Dock") && (strstr(cls, "Platter") || strstr(cls, "Background") || strstr(cls, "Material"))) {
      fix_dock_platter(view);
   }
   id subviews = send0(view, "subviews");
   size_t nsub = subviews ? (size_t)send0(subviews, "count") : 0;
   for (size_t i = 0; i < nsub; i++) {
      id sub = ((id (*)(id, SEL, size_t))objc_msgSend)(subviews, sel_registerName("objectAtIndex:"), i);
      fix_dock_views(sub);
   }
}

static void
look_at_windows(void *unused)
{
   rounds++;
   Class windows_class = objc_getClass("UIWindow");
   SEL all = sel_registerName("allWindowsIncludingInternalWindows:onlyVisibleWindows:");
   id windows = windows_class && class_respondsToSelector(object_getClass((id)windows_class), all) ?
      ((id (*)(id, SEL, BOOL, BOOL))objc_msgSend)((id)windows_class, all, YES, NO) : nil;
   bool wallpaper_on = access(DROP_DIR "wallpaper.on", F_OK) == 0;
   if (wallpaper_on && !picture && objc_getClass("UIImage")) {
      picture = ((id (*)(id, SEL, id))objc_msgSend)((id)objc_getClass("UIImage"), sel_registerName("imageWithContentsOfFile:"),
         nsstring(DROP_DIR "wallpaper.png"));
      if (picture)
         send0(picture, "retain");
   }
   size_t count = windows ? ((size_t (*)(id, SEL))objc_msgSend)(windows, sel_registerName("count")) : 0;
   if (rounds == 1 || rounds == 6)
      herodrm_log("herosb: round %u, %zu windows, picture %d, gestures %d, status bar hooks %d asked %d replaced %d", rounds, count, picture != nil, gestures_on, status_bar_kept, status_bar_asked, status_bar_replaced);
   for (size_t i = 0; i < count; i++) {
      id window = ((id (*)(id, SEL, size_t))objc_msgSend)(windows, sel_registerName("objectAtIndex:"), i);
      const char *name = object_getClassName(window);
      if (rounds == 6)
         herodrm_log("herosb: window %s", name);
      if (picture && strstr(name, "Wallpaper"))
         give_picture(window, false);
      else if (strcmp(name, "SBHomeScreenWindow") == 0) {
         if (picture) give_picture(window, true);
      }
      if (strstr(name, "StatusBarWindow")) {
         id layer = send0(window, "layer");
         if (layer) {
            ((void (*)(id, SEL, BOOL))objc_msgSend)(layer, sel_registerName("setOpaque:"), NO);
            ((void (*)(id, SEL, id))objc_msgSend)(layer, sel_registerName("setBackgroundColor:"), nil);
         }
      }
      fix_dock_views(window);
   }
   if (rounds < 6)
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, look_at_windows);
}

static long
says_gestures(id self, SEL cmd)
{
   return 2;
}

static BOOL
says_yes(id self, SEL cmd)
{
   return YES;
}

static struct {
   Class cls;
   Method method;
   Class (*orig)(id, SEL, id, id);
} pick_hooks[3];

static Class
concrete_phone_provider(void)
{
   Class c = objc_getClass("_UIStatusBarVisualProvider_LegacyPhone");
   return c ? c : objc_getClass("_UIStatusBarVisualProvider_Phone");
}

static Class
phone_takes_it(id self, SEL cmd, id screen, id info)
{
   status_bar_asked++;
   Class (*orig)(id, SEL, id, id) = NULL;
   for (size_t i = 0; i < sizeof(pick_hooks) / sizeof(pick_hooks[0]); i++) {
      if (pick_hooks[i].cls == (Class)self) {
         orig = pick_hooks[i].orig;
         break;
      }
   }
   if (!orig) {
      for (size_t i = 0; i < sizeof(pick_hooks) / sizeof(pick_hooks[0]); i++) {
         if (pick_hooks[i].orig) {
            orig = pick_hooks[i].orig;
            break;
         }
      }
   }
   Class c = orig ? orig(self, cmd, screen, info) : Nil;
   Class fallback = objc_getClass("_UIStatusBarVisualProvider_Fallback");
   if (c == Nil || (fallback != Nil && c == fallback)) {
      status_bar_replaced++;
      return concrete_phone_provider();
   }
   return c;
}

static void (*set_provider_was)(id, SEL, Class);

static void
set_provider(id self, SEL cmd, Class provider)
{
   if (provider == objc_getClass("_UIStatusBarVisualProvider_Fallback")) {
      status_bar_replaced++;
      provider = concrete_phone_provider();
   }
   set_provider_was(self, cmd, provider);
}

static void
keep_status_bar(void)
{
   static const char *const providers[] = { "_UIStatusBarVisualProvider_iOS", "_UIStatusBarVisualProvider_Phone",
      "_UIStatusBarVisualProvider_Fallback" };
   SEL pick = sel_registerName("visualProviderSubclassForScreen:visualProviderInfo:");
   for (size_t i = 0; i < sizeof(providers) / sizeof(providers[0]); i++) {
      Class provider = objc_getClass(providers[i]);
      Method method = provider ? class_getClassMethod(provider, pick) : NULL;
      if (method) {
         IMP prev = method_getImplementation(method);
         if (prev != (IMP)phone_takes_it) {
            pick_hooks[i].cls = provider;
            pick_hooks[i].method = method;
            pick_hooks[i].orig = (Class (*)(id, SEL, id, id))method_setImplementation(method, (IMP)phone_takes_it);
            status_bar_kept++;
         } else {
            for (size_t j = 0; j < i; j++) {
               if (pick_hooks[j].method == method) {
                  pick_hooks[i].cls = provider;
                  pick_hooks[i].method = method;
                  pick_hooks[i].orig = pick_hooks[j].orig;
                  break;
               }
            }
         }
      }
   }
   Class bar = objc_getClass("_UIStatusBar");
   Method setter = bar ? class_getInstanceMethod(bar, sel_registerName("setVisualProviderClass:")) : NULL;
   if (setter) {
      set_provider_was = (void (*)(id, SEL, Class))method_setImplementation(setter, (IMP)set_provider);
      status_bar_kept += 10;
   }
}

static void
ask_for_gestures(void)
{
   keep_status_bar();
   Class platform = objc_getClass("BSPlatform");
   Method type = platform ? class_getInstanceMethod(platform, sel_registerName("homeButtonType")) : NULL;
   if (type) {
      method_setImplementation(type, (IMP)says_gestures);
      gestures_on = true;
   }
   Class settings = objc_getClass("SBHomeGestureSettings");
   Method enabled = settings ? class_getInstanceMethod(settings, sel_registerName("isHomeGestureEnabled")) : NULL;
   if (enabled)
      method_setImplementation(enabled, (IMP)says_yes);
}

/*
 * SpringBoard's own frame rate caps (from Scion's inject_sb.c, Galaxy S9). Some of its animations ask for fewer frames
 * than the panel has: the crossfade of the page dots and the search pill after every page's slide is
 * CAFrameRateRangeMake(20, 30, 0), and CoreAnimation gives SpringBoard 30 a second for as long as it runs -- on the S9
 * half of all the refreshes missed while swiping. A range whose most is under 60 gets 60 as its most and preferred.
 * DROP_DIR fps.off leaves them as Apple set them.
 */
typedef struct { float minimum, maximum, preferred; } frame_rate_range_t;
static void (*fluid_set_range_was)(id, SEL, frame_rate_range_t, unsigned);
static void (*animation_set_range_was)(id, SEL, frame_rate_range_t, unsigned);
static unsigned ranges_raised;

static frame_rate_range_t
raise_range(frame_rate_range_t range)
{
   if (range.maximum > 0.0f && range.maximum < 60.0f) {
      range.maximum = 60.0f;
      range.preferred = 60.0f;
      ranges_raised++;
   }
   return range;
}

static void
fluid_set_range(id self, SEL cmd, frame_rate_range_t range, unsigned reason)
{
   fluid_set_range_was(self, cmd, raise_range(range), reason);
}

static void
animation_set_range(id self, SEL cmd, frame_rate_range_t range, unsigned reason)
{
   animation_set_range_was(self, cmd, raise_range(range), reason);
}

static void
raise_frame_rates(void)
{
   SEL set = sel_registerName("setFrameRateRange:highFrameRateReason:");
   Class fluid = objc_getClass("SBFFluidBehaviorSettings"), animation = objc_getClass("SBFAnimationSettings");
   Method m = fluid && !fluid_set_range_was ? class_getInstanceMethod(fluid, set) : NULL;
   if (m)
      fluid_set_range_was = (void (*)(id, SEL, frame_rate_range_t, unsigned))method_setImplementation(m, (IMP)fluid_set_range);
   m = animation && !animation_set_range_was ? class_getInstanceMethod(animation, set) : NULL;
   if (m)
      animation_set_range_was = (void (*)(id, SEL, frame_rate_range_t, unsigned))method_setImplementation(m, (IMP)animation_set_range);
   herodrm_log("herosb: frame rate caps raised to 60: fluid settings %s, animation settings %s",
      fluid_set_range_was ? "yes" : "NO", animation_set_range_was ? "yes" : "NO");
}

static void
report_ranges(void *unused)
{
   herodrm_log("herosb: %u frame rate ranges raised to 60 so far", ranges_raised);
}

/*
 * Without CommCenter, SBTelephonyManager retries CTServerConnection every 1.0 s (error 2, 5) and
 * resets SpringBoard's idle timer with reason "IdleTimerReset", preventing Auto-Lock from ever
 * firing. Real user touches/buttons reset backboardd's AttentionAwareness directly, and workspace
 * transitions use their own reasons, so suppressing repeated "IdleTimerReset" restores Auto-Lock.
 */
static void (*idle_reset_was)(id, SEL, id);
static id (*idle_update_was)(id, SEL, id);
static unsigned idle_reset_suppressed;

static bool
is_idle_timer_reset_reason(id reason)
{
   if (reason == nil)
      return false;
   const char *s = ((const char *(*)(id, SEL))objc_msgSend)(reason, sel_registerName("UTF8String"));
   return s != NULL && strcmp(s, "IdleTimerReset") == 0;
}

static void
my_idle_reset(id self, SEL cmd, id reason)
{
   if (is_idle_timer_reset_reason(reason)) {
      if (idle_reset_suppressed++ == 0)
         herodrm_log("herosb: suppressing spurious 1s IdleTimerReset (restores Auto-Lock)");
      return;
   }
   idle_reset_was(self, cmd, reason);
}

static id
my_idle_update(id self, SEL cmd, id reason)
{
   if (is_idle_timer_reset_reason(reason)) {
      if (idle_reset_suppressed++ == 0)
         herodrm_log("herosb: suppressing spurious 1s _updateIdleTimerForReason:IdleTimerReset");
      return nil;
   }
   return idle_update_was(self, cmd, reason);
}

static BOOL
says_no_mode(id self, SEL cmd, long mode)
{
   (void)self;
   (void)cmd;
   (void)mode;
   return NO;
}

static BOOL
says_no_0(id self, SEL cmd)
{
   (void)self;
   (void)cmd;
   return NO;
}

static void (*replica_set_shows_snapshot_was)(id, SEL, BOOL);
static void
my_replica_set_shows_snapshot(id self, SEL cmd, BOOL shows)
{
   (void)shows;
   if (replica_set_shows_snapshot_was)
      replica_set_shows_snapshot_was(self, cmd, NO);
}

static void (*wallpaper_effect_cfg_was)(id, SEL);
static unsigned wallpaper_effect_fixed;
#define EFFECT_BLUR_TAG 0x48455231

static id g_poster_vc;
static void (*poster_set_var_was)(id, SEL, long);
static id (*poster_portal_prov_was)(id, SEL, long);
static id (*sb_new_fake_blur_was)(id, SEL, long, long, unsigned long);
static id (*pb_new_fake_blur_was)(id, SEL, long, long, unsigned long);
static unsigned portal_blur_made;

static void
my_poster_set_var(id self, SEL cmd, long variant)
{
   g_poster_vc = self;
   if (poster_set_var_was)
      poster_set_var_was(self, cmd, variant);
}

static id
my_poster_portal_prov(id self, SEL cmd, long variant)
{
   g_poster_vc = self;
   return poster_portal_prov_was ? poster_portal_prov_was(self, cmd, variant) : nil;
}

static id
make_portal_effect_view(long variant, long style, unsigned long opts)
{
   /* Portal variant 0 (Lock Screen) always; for variant 1 (Home Screen), only portal
    * CoverSheet's panel backdrop (style <= 2 && opts != 0). Portaling var=1 with
    * style > 2 or opts == 0 (e.g. app launch zoom style=14 opts=0) creates a
    * self-referential CAPortalLayer cycle inside CALayerGetSuperlayer. */
   if (!g_poster_vc || (variant != 0 && (style > 2 || opts == 0))) {
      static unsigned skipped_logged;
      if (skipped_logged++ < 12)
         herodrm_log("herosb: skipped portal fakeBlur (var=%ld style=%ld opts=%#lx pvc=%d)", variant, style, opts, g_poster_vc != nil);
      return nil;
   }
   Class pcls = objc_getClass("PBUIPortalReplicaEffectView");
   if (!pcls)
      return nil;
   id prov = ((id (*)(id, SEL, long))objc_msgSend)(g_poster_vc, sel_registerName("portalSourceProviderForVariant:"), variant);
   if (!prov)
      return nil;
   rect_t zero = { 0, 0, 0, 0 };
   id v = ((id (*)(id, SEL, rect_t))objc_msgSend)(send0((id)pcls, "alloc"), sel_registerName("initWithFrame:"), zero);
   if (!v)
      return nil;
   ((void (*)(id, SEL, id))objc_msgSend)(v, sel_registerName("setProvider:"), prov);
   ((void (*)(id, SEL, unsigned long))objc_msgSend)(v, sel_registerName("setTransformOptions:"), opts);
   ((void (*)(id, SEL, long))objc_msgSend)(v, sel_registerName("requestStyle:"), style);
   if (++portal_blur_made <= 16)
      herodrm_log("herosb: vended live PBUIPortalReplicaEffectView (var=%ld style=%ld opts=%#lx)", variant, style, opts);
   return v; /* +1 retained (Cocoa 'new*' convention) */
}

static id
my_sb_new_fake_blur(id self, SEL cmd, long variant, long style, unsigned long opts)
{
   id orig = sb_new_fake_blur_was ? sb_new_fake_blur_was(self, cmd, variant, style, opts) : nil;
   Class fake = objc_getClass("PBUIFakeBlurView");
   if (!orig || (fake && ((BOOL (*)(id, SEL, Class))objc_msgSend)(orig, sel_registerName("isKindOfClass:"), fake))) {
      id live = make_portal_effect_view(variant, style, opts);
      if (live) {
         if (orig)
            CFRelease((CFTypeRef)orig);
         return live;
      }
   }
   return orig;
}

static id
my_pb_new_fake_blur(id self, SEL cmd, long variant, long style, unsigned long opts)
{
   id orig = pb_new_fake_blur_was ? pb_new_fake_blur_was(self, cmd, variant, style, opts) : nil;
   Class fake = objc_getClass("PBUIFakeBlurView");
   if (!orig || (fake && ((BOOL (*)(id, SEL, Class))objc_msgSend)(orig, sel_registerName("isKindOfClass:"), fake))) {
      id live = make_portal_effect_view(variant, style, opts);
      if (live) {
         if (orig)
            CFRelease((CFTypeRef)orig);
         return live;
      }
   }
   return orig;
}

static long
blur_style_for_wallpaper(long wp_style)
{
   switch (wp_style) {
   case 4: case 5: case 6: case 7: case 9: case 10: case 11: case 12:
   case 22: case 23: case 25: case 26:
      return 1;  /* UIBlurEffectStyleLight */
   case 8: case 15:
      return 2;  /* UIBlurEffectStyleDark */
   case 3: case 13: case 14: case 28: case 29: case 30:
      return 10; /* UIBlurEffectStyleSystemChromeMaterial */
   default:
      return -1; /* style <= 2 (invalid/Normal/Hidden/Black) or TintOnly: no blur view */
   }
}

static void
my_wallpaper_effect_cfg(id self, SEL cmd)
{
   if (wallpaper_effect_cfg_was)
      wallpaper_effect_cfg_was(self, cmd);
   id blur_view = send0(self, "blurView");
   id tblur = send0(self, "transitionBlurView");
   Class fake = objc_getClass("PBUIFakeBlurView");
   BOOL bv_fake = blur_view && fake && ((BOOL (*)(id, SEL, Class))objc_msgSend)(blur_view, sel_registerName("isKindOfClass:"), fake);
   BOOL tb_fake = tblur && fake && ((BOOL (*)(id, SEL, Class))objc_msgSend)(tblur, sel_registerName("isKindOfClass:"), fake);
   if (!bv_fake && !tb_fake) {
      /* Already backed by live PBUIPortalReplicaEffectView / PBUIEffectTrackingReplicaView: remove any fallback view. */
      id live = ((id (*)(id, SEL, long))objc_msgSend)(self, sel_registerName("viewWithTag:"), EFFECT_BLUR_TAG);
      if (live)
         ((void (*)(id, SEL, BOOL))objc_msgSend)(live, sel_registerName("setHidden:"), YES);
      return;
   }
   long style = ((long (*)(id, SEL))objc_msgSend)(self, sel_registerName("wallpaperStyle"));
   BOOL needs_blur = style > 2 && ((BOOL (*)(id, SEL, long))objc_msgSend)(self, sel_registerName("_needsBlurViewForStyle:"), style);
   long ube_style = needs_blur ? blur_style_for_wallpaper(style) : -1;
   if (bv_fake) {
      ((void (*)(id, SEL, BOOL))objc_msgSend)(blur_view, sel_registerName("setHidden:"), YES);
      ((void (*)(id, SEL, double))objc_msgSend)(blur_view, sel_registerName("setAlpha:"), 0.0);
   }
   if (tb_fake) {
      ((void (*)(id, SEL, BOOL))objc_msgSend)(tblur, sel_registerName("setHidden:"), YES);
      ((void (*)(id, SEL, double))objc_msgSend)(tblur, sel_registerName("setAlpha:"), 0.0);
   }
   id live = ((id (*)(id, SEL, long))objc_msgSend)(self, sel_registerName("viewWithTag:"), EFFECT_BLUR_TAG);
   if (ube_style < 0) {
      if (live)
         ((void (*)(id, SEL, BOOL))objc_msgSend)(live, sel_registerName("setHidden:"), YES);
      return;
   }
   ((void (*)(id, SEL, BOOL))objc_msgSend)(self, sel_registerName("setOpaque:"), NO);
   Class ube = objc_getClass("UIBlurEffect"), uve = objc_getClass("UIVisualEffectView");
   if (ube && uve) {
      id eff = ((id (*)(id, SEL, long))objc_msgSend)((id)ube, sel_registerName("effectWithStyle:"), ube_style);
      if (!live) {
         live = ((id (*)(id, SEL, id))objc_msgSend)(send0((id)uve, "alloc"), sel_registerName("initWithEffect:"), eff);
         if (live) {
            rect_t bounds = ((rect_t (*)(id, SEL))objc_msgSend)(self, sel_registerName("bounds"));
            ((void (*)(id, SEL, rect_t))objc_msgSend)(live, sel_registerName("setFrame:"), bounds);
            ((void (*)(id, SEL, unsigned long))objc_msgSend)(live, sel_registerName("setAutoresizingMask:"), 18);
            ((void (*)(id, SEL, long))objc_msgSend)(live, sel_registerName("setTag:"), EFFECT_BLUR_TAG);
            ((void (*)(id, SEL, BOOL))objc_msgSend)(live, sel_registerName("setUserInteractionEnabled:"), NO);
            ((void (*)(id, SEL, id, long))objc_msgSend)(self, sel_registerName("insertSubview:atIndex:"), live, 0);
            if (++wallpaper_effect_fixed <= 8)
               herodrm_log("herosb: live UIVisualEffectView in %s (style %ld -> blur %ld)", object_getClassName(self), style, ube_style);
         }
      } else if (eff) {
         ((void (*)(id, SEL, id))objc_msgSend)(live, sel_registerName("setEffect:"), eff);
      }
   }
   if (live)
      ((void (*)(id, SEL, BOOL))objc_msgSend)(live, sel_registerName("setHidden:"), NO);
}

/*
 * Without Metal, PBUIMaterialCompositor has renderer == nil, so PBUIFakeBlurView renders an
 * empty/black IOSurface (b0=0) in CoverSheet's panelWallpaperEffectView and Safari Tabs.
 * Replace broken PBUIFakeBlurView vending with Apple's native PBUIPortalReplicaEffectView
 * (live CAPortalLayer + _UIBackdropView) backed by PBUIPosterViewController's portal provider.
 */
static void
fix_wallpaper_replicas(void)
{
   dlopen("/System/Library/PrivateFrameworks/PaperBoardUI.framework/PaperBoardUI", RTLD_LAZY);
   Class home = objc_getClass("PBUIPosterHomeViewController");
   int hooked = 0;
   if (home) {
      Method m1 = class_getInstanceMethod(home, sel_registerName("showsSnapshotWhenIdleForMode:"));
      if (m1) { method_setImplementation(m1, (IMP)says_no_mode); hooked++; }
      Method m2 = class_getInstanceMethod(home, sel_registerName("canShowSnapshot"));
      if (m2) { method_setImplementation(m2, (IMP)says_no_0); hooked++; }
   }
   Class rep = objc_getClass("PBUIEffectTrackingReplicaView");
   if (rep) {
      Method m3 = class_getInstanceMethod(rep, sel_registerName("setShowsSnapshot:"));
      if (m3 && !replica_set_shows_snapshot_was) {
         replica_set_shows_snapshot_was = (void (*)(id, SEL, BOOL))method_setImplementation(m3, (IMP)my_replica_set_shows_snapshot);
         hooked++;
      }
      Method m4 = class_getInstanceMethod(rep, sel_registerName("showsSnapshot"));
      if (m4) { method_setImplementation(m4, (IMP)says_no_0); hooked++; }
   }
   Class pvc = objc_getClass("PBUIPosterViewController");
   if (pvc) {
      Method mp1 = class_getInstanceMethod(pvc, sel_registerName("setActiveVariant:"));
      if (mp1 && !poster_set_var_was) {
         poster_set_var_was = (void (*)(id, SEL, long))method_setImplementation(mp1, (IMP)my_poster_set_var);
         hooked++;
      }
      Method mp2 = class_getInstanceMethod(pvc, sel_registerName("portalSourceProviderForVariant:"));
      if (mp2 && !poster_portal_prov_was) {
         poster_portal_prov_was = (id (*)(id, SEL, long))method_setImplementation(mp2, (IMP)my_poster_portal_prov);
         hooked++;
      }
   }
   Class sbwc = objc_getClass("SBWallpaperController");
   if (sbwc) {
      Method msb = class_getInstanceMethod(sbwc, sel_registerName("newFakeBlurViewForVariant:style:transformOptions:"));
      if (msb && !sb_new_fake_blur_was) {
         sb_new_fake_blur_was = (id (*)(id, SEL, long, long, unsigned long))method_setImplementation(msb, (IMP)my_sb_new_fake_blur);
         hooked++;
      }
   }
   Class pbwc = objc_getClass("PBUIWallpaperViewController");
   if (pbwc) {
      Method mpb = class_getInstanceMethod(pbwc, sel_registerName("newFakeBlurViewForVariant:style:transformOptions:"));
      if (mpb && !pb_new_fake_blur_was) {
         pb_new_fake_blur_was = (id (*)(id, SEL, long, long, unsigned long))method_setImplementation(mpb, (IMP)my_pb_new_fake_blur);
         hooked++;
      }
   }
   Class eff = objc_getClass("PBUIWallpaperEffectViewBase");
   if (eff) {
      Method m5 = class_getInstanceMethod(eff, sel_registerName("_configureForCurrentBlurStyle"));
      if (m5 && !wallpaper_effect_cfg_was) {
         wallpaper_effect_cfg_was = (void (*)(id, SEL))method_setImplementation(m5, (IMP)my_wallpaper_effect_cfg);
         hooked++;
      }
   }
   herodrm_log("herosb: wallpaper replica + portal-effect-view hooks installed (%d)", hooked);
}

static void
fix_idle_timer(void)
{
   Class cls = objc_getClass("SBIdleTimerGlobalCoordinator");
   if (!cls)
      return;
   Method m = class_getInstanceMethod(cls, sel_registerName("resetIdleTimerForReason:"));
   if (m && !idle_reset_was) {
      idle_reset_was = (void (*)(id, SEL, id))method_setImplementation(m, (IMP)my_idle_reset);
      herodrm_log("herosb: hooked SBIdleTimerGlobalCoordinator resetIdleTimerForReason:");
   }
   Method m2 = class_getInstanceMethod(cls, sel_registerName("_updateIdleTimerForReason:"));
   if (m2 && !idle_update_was) {
      char rtype[8] = "";
      method_getReturnType(m2, rtype, sizeof(rtype));
      if (rtype[0] == 'v') {
         idle_update_was = (id (*)(id, SEL, id))method_setImplementation(m2, (IMP)my_idle_update);
         herodrm_log("herosb: hooked SBIdleTimerGlobalCoordinator _updateIdleTimerForReason: (void)");
      }
   }
}

__attribute__((constructor)) static void
herosb_start(void)
{
   void (*set_uncaught)(void (*)(id)) = (void (*)(void (*)(id)))dlsym(RTLD_DEFAULT, "NSSetUncaughtExceptionHandler");
   if (set_uncaught)
      set_uncaught(sb_uncaught);
   setenv("CA_DISABLE_FRAMEBUFFER_COMPRESSION", "1", 1);
   CFPreferencesSetAppValue(CFSTR("CAEnableFramebufferCompression"), kCFBooleanFalse, kCFPreferencesCurrentApplication);
   CFPreferencesSetAppValue(CFSTR("CAEnableIOSurfaceCompression"), kCFBooleanFalse, kCFPreferencesCurrentApplication);
   CFPreferencesSetAppValue(CFSTR("CAEnableDeepFramebuffer"), kCFBooleanFalse, kCFPreferencesCurrentApplication);
   if (access(DROP_DIR "fps.off", F_OK) != 0) {
      raise_frame_rates();
      dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, report_ranges);
   }
   fix_idle_timer();
   fix_wallpaper_replicas();
   if (access(DROP_DIR "gestures.off", F_OK) != 0)
      ask_for_gestures();
   dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dispatch_get_main_queue(), NULL, look_at_windows);
}
