// Subway Surfers (1.78, Unity 5.5 Mono) on a handheld: the pad drives the game's own screens.
//   UA_SUBWAY=1   on UnityMain after each frame the game's state is read through libmono's embedding
//                 API (every 0.1 s): SYBO.Subway.Game (paused, running) and UIScreenController (top
//                 screen, current popup). From that a mode:
//                   run        running: pointer off (pointer.c's UA_SWIPE: the d-pad swipes)
//                              Start: a tap on the pause button
//                   pause      paused: pointer on. Start: a tap on Resume, pointer off
//                   front      FrontScreen: pointer off. A: tap to play. Start: the game's own
//                              QuitApplicationPopup (UIScreenController.PushPopup)
//                   quit       that popup: pointer off. A: its YesClicked (save, Application.Quit),
//                              B or Start: its NoClicked; an (A) and a (B) drawn by its buttons
//                   celebrate  CelebrationPopup (new high score, mystery boxes): pointer off.
//                              A: its FingerPressed + FingerReleased (what a tap does)
//                   gameover   GameOverScreen: pointer off. A: Play, B: Home, Y: Boosts, each
//                              button with its letter drawn in its bottom-right corner
//                   other      any other screen or popup: pointer on
//                 Only changes of mode move the pointer, so Select still toggles it in between; while
//                 the pointer is on, A and B stay the mouse's.
//                 The game's English strings for "Tap to ..." become "Press (A) to ..." and the quit
//                 popup's buttons "Yes" / "No" (Strings.values, once it is loaded).
//   UA_FRAME_RATE=<n>   Application.targetFrameRate = n and QualitySettings.vSyncCount = 0, kept.
//   UA_SUBWAY_PAUSE=<x>/<y>, UA_SUBWAY_RESUME=<x>/<y>   where those buttons are, as fractions of the
//                 screen (defaults: the 640x480 layout, 0.034/0.046 and 0.625/0.908).
#include "subway.h"
#include "hitches.h"
#include "pointer.h"
#include "glpresent.h"
#include "../jni/unityplayer.h"
#include "../loader/so_loader.h"

#include <dlfcn.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

enum { M_NONE, M_RUN, M_PAUSE, M_FRONT, M_QUIT, M_CELEB, M_GAMEOVER, M_OTHER, M_SAVEME, M_BOOSTS, M_PRIZES, M_CLOSE, M_NAV };
static const char *mode_name[] = { "none", "run", "pause", "front", "quit", "celebrate", "gameover", "other", "saveme", "boosts", "prizes", "close", "menu" };
enum { ACT_NONE, ACT_QUIT_OPEN, ACT_YES, ACT_NO, ACT_CELEB, ACT_REVIVE, ACT_SKIP_REVIVE, ACT_CLOSE, ACT_B_A, ACT_B_X, ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_GN_A, ACT_GN_L, ACT_GN_R, ACT_GN_B, ACT_PW1, ACT_PW2 };
static volatile int aq[16], aq_w, aq_r;   // the actions the pad asked for, UI thread -> UnityMain
static void act_push(int a) { int w = aq_w; aq[w & 15] = a; __atomic_store_n(&aq_w, w + 1, __ATOMIC_RELEASE); }
static char g_popup[64], g_top[64];
static void pw_use(int n);
static void *children(void *comp, void *type);
static void hide_go(void *go, const char *what);
static void *t_collider, *t_footer, *f_ft_earn, *f_ft_store, *f_ft_menu, *f_fs_anchor[3];
static char g_navname[64], g_back_name[64];
static double g_back_t;
static void nav_tick(int fresh, const char *name);
static void nav_action(int a);
static void nav_back_check(int mode, const char *name);
static void gameover_fixes(void);
static int prize_rect(void *item, const float *buy, float *out);
static void resolve_menus(void *img, void *ue);                  // the current popup's name (UnityMain)

static int g_on, g_state;               // g_state: 0 not resolved, 1 ready, -1 off
static double g_last;
static volatile int g_mode = M_NONE, g_action;
static float pause_x = 0.034f, pause_y = 0.046f, resume_x = 0.625f, resume_y = 0.908f;
static struct {
    void *(*image_loaded)(const char *);
    void *(*class_from_name)(void *, const char *, const char *);
    void *(*method)(void *, const char *, int);
    void *(*invoke)(void *, void *, void **, void **);
    void *(*unbox)(void *);
    void *(*object_class)(void *);
    const char *(*class_name)(void *);
    char *(*to_utf8)(void *);
    void (*mfree)(void *);
    void *(*string_new)(void *, const char *);
    void *(*domain_get)(void);
    void *(*field)(void *, const char *);
    void (*field_get)(void *, void *, void *);
    void *(*vtable)(void *, void *);
    void (*field_static_get)(void *, void *, void *);
    void *(*type_obj)(void *, void *);
    void *(*class_type)(void *);
    void *(*object_new)(void *, void *);
    void (*field_set)(void *, void *, void *);
} I;
static void resolve_ui(void *img, void *ue);
static int fps_want, fps_logged;
static void *m_get_fps, *m_set_fps, *m_get_vs, *m_set_vs;
static void *m_instantiated, *m_instance, *m_paused, *m_state, *m_run, *m_jet, *m_pogo;
// UIScreenController
static void *m_ui_has, *m_ui_inst, *m_ui_top, *m_ui_popup_on, *m_ui_popup, *m_ui_cache, *m_ui_push_popup;
// Strings.values (Dictionary<string,string>)
static void *k_strings, *f_values;
// placing the quit popup's letters: UnityEngine + NGUI
static void *m_get_go, *m_get_layer, *m_find_cam, *m_w2s, *m_corners, *m_scr_h, *m_scr_w;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

void subway_init(void)
{
    const char *e = getenv("UA_SUBWAY");
    g_on = e && *e && *e != '0';
    fps_want = getenv("UA_FRAME_RATE") ? atoi(getenv("UA_FRAME_RATE")) : 0;
    if (getenv("UA_SUBWAY_PAUSE")) sscanf(getenv("UA_SUBWAY_PAUSE"), "%f/%f", &pause_x, &pause_y);
    if (getenv("UA_SUBWAY_RESUME")) sscanf(getenv("UA_SUBWAY_RESUME"), "%f/%f", &resume_x, &resume_y);
}

static int resolve(void)
{
    void *h = mono_runtime_lib();
    if (!h) { fprintf(stderr, "[subway] no libmono: off\n"); return -1; }
#define S(f, n) (*(void **)&I.f = so_dlsym(h, n))
    if (!S(image_loaded, "mono_image_loaded") || !S(class_from_name, "mono_class_from_name") ||
        !S(method, "mono_class_get_method_from_name") || !S(invoke, "mono_runtime_invoke") || !S(unbox, "mono_object_unbox"))
    { fprintf(stderr, "[subway] libmono lacks the embedding API: off\n"); return -1; }
    S(object_class, "mono_object_get_class"); S(class_name, "mono_class_get_name");
    S(to_utf8, "mono_string_to_utf8"); S(mfree, "mono_free"); S(string_new, "mono_string_new");
    S(domain_get, "mono_domain_get"); S(field, "mono_class_get_field_from_name");
    S(field_get, "mono_field_get_value"); S(vtable, "mono_class_vtable");
    S(field_static_get, "mono_field_static_get_value");
    S(type_obj, "mono_type_get_object"); S(class_type, "mono_class_get_type");
    S(object_new, "mono_object_new"); S(field_set, "mono_field_set_value");
#undef S
    void *img = I.image_loaded("Assembly-CSharp");
    if (!img) return 0;                                 // not loaded yet
    // the frame rate cap (UA_FRAME_RATE=<n>): Unity 5.5 registers its internal calls without the
    // loader seeing them (framerate.c never wraps them), so Application.targetFrameRate is set here
    void *ue = I.image_loaded("UnityEngine");
    void *app = ue ? I.class_from_name(ue, "UnityEngine", "Application") : NULL;
    if (app && fps_want > 0) { m_get_fps = I.method(app, "get_targetFrameRate", 0); m_set_fps = I.method(app, "set_targetFrameRate", 1); }
    // before 2021.1 Unity's Android player follows QualitySettings.vSyncCount over targetFrameRate
    void *qs = ue ? I.class_from_name(ue, "UnityEngine", "QualitySettings") : NULL;
    if (qs && fps_want > 0) { m_get_vs = I.method(qs, "get_vSyncCount", 0); m_set_vs = I.method(qs, "set_vSyncCount", 1); }
    void *k = I.class_from_name(img, "SYBO.Subway", "Game");
    if (!k) { fprintf(stderr, "[subway] no SYBO.Subway.Game: off\n"); return -1; }
    m_instantiated = I.method(k, "get_IsInstantiated", 0);
    m_instance = I.method(k, "get_Instance", 0);
    m_paused = I.method(k, "get_IsPaused", 0);
    m_state = I.method(k, "get_CharacterState", 0);
    m_run = I.method(k, "get_RunningState", 0);
    m_jet = I.method(k, "get_JetpackState", 0);
    m_pogo = I.method(k, "get_PogoStickState", 0);
    if (!m_instantiated || !m_instance || !m_paused || !m_state || !m_run)
    { fprintf(stderr, "[subway] SYBO.Subway.Game lacks the members read: off\n"); return -1; }

    void *ui = I.class_from_name(img, "", "UIScreenController");
    if (ui && I.to_utf8)
    {
        m_ui_has = I.method(ui, "get_IsInstanced", 0);
        m_ui_inst = I.method(ui, "get_Instance", 0);
        m_ui_top = I.method(ui, "GetTopScreenName", 0);
        m_ui_popup_on = I.method(ui, "get_isShowingPopup", 0);
        m_ui_popup = I.method(ui, "GetCurrentPopupName", 0);
        m_ui_cache = I.method(ui, "GetScreenFromCache", 1);
        m_ui_push_popup = I.method(ui, "PushPopup", 1);   // the first PushPopup with 1 parameter: (string)
    }
    if (!m_ui_inst || !m_ui_top) fprintf(stderr, "[subway] no UIScreenController: the screens' buttons are off\n");
    k_strings = I.class_from_name(img, "", "Strings");
    f_values = k_strings && I.field ? I.field(k_strings, "values") : NULL;

    void *comp = ue ? I.class_from_name(ue, "UnityEngine", "Component") : NULL;
    void *go = ue ? I.class_from_name(ue, "UnityEngine", "GameObject") : NULL;
    void *cam = ue ? I.class_from_name(ue, "UnityEngine", "Camera") : NULL;
    void *scr = ue ? I.class_from_name(ue, "UnityEngine", "Screen") : NULL;
    void *ngt = I.class_from_name(img, "", "NGUITools");
    void *wid = I.class_from_name(img, "", "UIWidget");
    if (comp) m_get_go = I.method(comp, "get_gameObject", 0);
    if (go) m_get_layer = I.method(go, "get_layer", 0);
    if (cam) m_w2s = I.method(cam, "WorldToScreenPoint", 1);
    if (scr) { m_scr_h = I.method(scr, "get_height", 0); m_scr_w = I.method(scr, "get_width", 0); }
    if (ngt) m_find_cam = I.method(ngt, "FindCameraForLayer", 1);
    if (wid) m_corners = I.method(wid, "get_worldCorners", 0);
    resolve_ui(img, ue);
    fprintf(stderr, "[subway] on: pointer follows the game, pad buttons on its screens (strings %s, placing %s)\n",
            f_values ? "yes" : "no", m_get_go && m_get_layer && m_w2s && m_find_cam && m_corners ? "yes" : "no");
    return 1;
}

static void *call(void *m, void *obj)
{
    if (!m) return NULL;
    void *exc = NULL;
    void *r = I.invoke(m, obj, NULL, &exc);
    return exc ? NULL : r;
}

static void *call1(void *m, void *obj, void *arg)
{
    if (!m) return NULL;
    void *exc = NULL, *args[1] = { arg };
    void *r = I.invoke(m, obj, args, &exc);
    return exc ? NULL : r;
}

static int truth(void *m, void *obj)
{
    void *r = call(m, obj);
    return r && *(uint8_t *)I.unbox(r);
}

static int integer(void *m, void *obj, int dflt)
{
    void *r = call(m, obj);
    return r ? *(int *)I.unbox(r) : dflt;
}

static void *mstr(const char *s) { return I.string_new(I.domain_get(), s); }

// a C copy of a System.String result (n bytes, "" when none)
static void cstr(void *s, char *out, int n)
{
    out[0] = 0;
    if (!s) return;
    char *u = I.to_utf8(s);
    if (!u) return;
    snprintf(out, n, "%s", u);
    if (I.mfree) I.mfree(u);
}

// a method of an object's own class (or the first base class that has it)
static void *omethod(void *obj, const char *name, int n)
{
    return obj ? I.method(I.object_class(obj), name, n) : NULL;
}

/* ---- the game's strings ------------------------------------------------------------------------ */
static const char *const overrides[][2] = {
    { "CELEBRATION_POPUP_CONTINUE", "Press (A) to continue" },
    { "DUEL_RESULT_POPUP_CONTINUE", "Press (A) to continue" },
    { "CELEBRATION_POPUP_OPEN", "Press (A) to open" },
    { "FRONT_UI_TAP_TO_PLAY", "Press (A) to play" },
    { "QUIT_APPLICATION_POPUP_YES", "Yes" },
    { "QUIT_APPLICATION_POPUP_NO", "No" },
    { "PRIVACY_POLICY_POPUP_TITLE", "About this port" },
    { "PRIVACY_POLICY_POPUP_DESCRIPTION", "Unofficial fan port for dArkOS, made by a fan who wanted to play it on a handheld.\nNot affiliated with SYBO or Kiloo. No piracy: just preservation and fun.\nThe companies may ask for it to be taken down, and it will gladly be removed." },
    { "PRIVACY_POLICY_POPUP_DESCRIPTION_SUB", " " },
    { "PRIVACY_POLICY_POPUP_NO", "Close" },
    { "SETTINGS_POPUP_PRIVACY_DESCRIPTION", "About this fan-made port" },
};

static void strings_frame(void)
{
    static void *last_dict;
    static int last_count;
    if (!f_values || !I.vtable || !I.field_static_get || !I.string_new || !I.domain_get) return;
    void *vt = I.vtable(I.domain_get(), k_strings);
    void *dict = NULL;
    if (!vt) return;
    I.field_static_get(vt, f_values, &dict);
    if (!dict) return;
    void *m_count = omethod(dict, "get_Count", 0), *m_set = omethod(dict, "set_Item", 2);
    int count = integer(m_count, dict, 0);
    // only into the loaded table (an Add of a key put in before would throw in the game's loader)
    if (count < 100 || !m_set || (dict == last_dict && count == last_count)) return;
    int done = 0;
    for (unsigned i = 0; i < sizeof overrides / sizeof overrides[0]; i++)
    {
        void *exc = NULL, *args[2] = { mstr(overrides[i][0]), mstr(overrides[i][1]) };
        I.invoke(m_set, dict, args, &exc);
        done += !exc;
    }
    fprintf(stderr, "[subway] strings: %d of %d set (%d entries)\n", done, (int)(sizeof overrides / sizeof overrides[0]), count);
    last_dict = dict;
    last_count = integer(m_count, dict, count);
}

/* ---- the letters drawn on the game's buttons (render thread) -------------------------------------- */
struct icon { short x, y; char c; };
static struct icon icons[8];
struct frame { short x0, y0, x1, y1; char glow; };
static struct frame frames[4];
static volatile int n_frames;
static volatile int n_icons;
static int scr_w = 640, scr_h = 480;

// Game over (640x480 layout): Home, Boosts, Play; the letters in their bottom-right corners
static void icons_gameover(void)
{
    float sx = scr_w / 640.f, sy = scr_h / 480.f;
    icons[0] = (struct icon){ (short)(231 * sx), (short)(454 * sy), 'B' };
    icons[1] = (struct icon){ (short)(309 * sx), (short)(454 * sy), 'Y' };
    icons[2] = (struct icon){ (short)(465 * sx), (short)(454 * sy), 'A' };
    n_icons = 3;
}

// where a NGUI widget is on the screen: its corners (bottom left, top left, top right, bottom right)
// through the camera that draws its layer; screen pixels, y from the top
static int widget_rect(void *w, float *x0, float *y0, float *x1, float *y1)
{
    if (!w || !m_corners || !m_get_go || !m_get_layer || !m_find_cam || !m_w2s) return 0;
    void *go = call(m_get_go, w);
    int layer = go ? integer(m_get_layer, go, -1) : -1;
    if (layer < 0) return 0;
    void *cam = call1(m_find_cam, NULL, &layer);
    void *arr = call(m_corners, w);
    if (!cam || !arr) return 0;
    float *v = (float *)((char *)arr + 16);            // MonoArray (32-bit): vtable, sync, bounds, length
    float xs[4], ys[4];
    for (int i = 0; i < 4; i++)
    {
        void *p = call1(m_w2s, cam, v + 3 * i);
        if (!p) return 0;
        float *s = (float *)I.unbox(p);
        xs[i] = s[0]; ys[i] = scr_h - s[1];
    }
    *x0 = fminf(xs[0], xs[1]); *x1 = fmaxf(xs[2], xs[3]);
    *y0 = fminf(ys[1], ys[2]); *y1 = fmaxf(ys[0], ys[3]);
    return 1;
}

static void icons_quit(void *popup)
{
    static int logged;
    void *k = popup ? I.object_class(popup) : NULL;
    void *fy = k && I.field ? I.field(k, "_yesLabel") : NULL, *fn = k && I.field ? I.field(k, "_noLabel") : NULL;
    void *yes = NULL, *no = NULL;
    if (fy && I.field_get) I.field_get(popup, fy, &yes);
    if (fn && I.field_get) I.field_get(popup, fn, &no);
    float a[4] = { 0 }, b[4] = { 0 };
    int n = 0;
    // the letter to the left of each button's word, as a game controller prompt
    if (widget_rect(yes, &a[0], &a[1], &a[2], &a[3]))
        icons[n++] = (struct icon){ (short)((a[0] + a[2]) / 2 - 34), (short)((a[1] + a[3]) / 2), 'A' };
    if (widget_rect(no, &b[0], &b[1], &b[2], &b[3]))
        icons[n++] = (struct icon){ (short)((b[0] + b[2]) / 2 - 28), (short)((b[1] + b[3]) / 2), 'B' };
    if (logged++ < 3)
        fprintf(stderr, "[subway] quit popup: yes %s %.0f,%.0f-%.0f,%.0f no %.0f,%.0f-%.0f,%.0f\n", n ? "placed" : "not placed",
                a[0], a[1], a[2], a[3], b[0], b[1], b[2], b[3]);
    n_icons = n;
}

#define GL_SCISSOR_BOX 0x0C10
#define GL_SCISSOR_TEST 0x0C11
#define GL_COLOR_CLEAR_VALUE 0x0C22
#define GL_COLOR_WRITEMASK 0x0C23
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_FRAMEBUFFER 0x8D40
#define GL_RASTERIZER_DISCARD 0x8C89
#define GL_VERSION 0x1F02
static struct {
    void (*Enable)(unsigned), (*Disable)(unsigned);
    unsigned char (*IsEnabled)(unsigned);
    void (*Scissor)(int, int, int, int);
    void (*ClearColor)(float, float, float, float);
    void (*Clear)(unsigned);
    void (*GetIntegerv)(unsigned, int *);
    void (*GetFloatv)(unsigned, float *);
    void (*GetBooleanv)(unsigned, unsigned char *);
    void (*ColorMask)(unsigned char, unsigned char, unsigned char, unsigned char);
    void (*BindFramebuffer)(unsigned, unsigned);
    const unsigned char *(*GetString)(unsigned);
} gl;
static int gl_state, gl_es2;

static int gl_resolve(void)
{
    if (gl_state) return gl_state > 0;
    void *h = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_GLOBAL);
    if (!h) h = dlopen("libGLESv2.so", RTLD_NOW | RTLD_GLOBAL);
#define G(n) (*(void **)&gl.n = h ? dlsym(h, "gl" #n) : NULL, gl.n != NULL)
    int ok = G(Enable) & G(Disable) & G(IsEnabled) & G(Scissor) & G(ClearColor) & G(Clear) & G(GetIntegerv) &
             G(GetFloatv) & G(GetBooleanv) & G(ColorMask) & G(BindFramebuffer) & G(GetString);
#undef G
    gl_state = ok ? 1 : -1;
    if (!ok) return 0;
    const char *v = (const char *)gl.GetString(GL_VERSION);
    gl_es2 = v && strstr(v, "OpenGL ES 2") != NULL;
    return 1;
}

static const char *glyph(char c)
{
    switch (c)
    {
    case 'A': return " XXX X   XX   XXXXXXX   XX   XX   X";
    case 'B': return "XXXX X   XX   XXXXX X   XX   XXXXX ";
    case 'Y': return "X   XX   X X X   X    X    X    X  ";
    case 'X': return "X   XX   X X X   X   X X X   XX   X";
    case 'S': return " XXXXX    X     XXX     X    XXXXX ";
    case 'E': return "XXXXXX    X    XXXX X    X    XXXXX";
    case 'L': return "X    X    X    X    X    X    XXXXX";
    case 'C': return " XXXXX    X    X    X    X     XXXX";
    case 'T': return "XXXXX  X    X    X    X    X    X  ";
    }
    return NULL;
}

static void box(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0 || x >= scr_w || y >= scr_h || x + w <= 0 || y + h <= 0) return;
    gl.Scissor(x, scr_h - y - h, w, h);
    gl.Clear(GL_COLOR_BUFFER_BIT);
}

static void disc(int cx, int cy, float r)
{
    for (int dy = -(int)ceilf(r); dy < (int)ceilf(r); dy++)
    {
        float yy = dy + 0.5f, d = r * r - yy * yy;
        if (d <= 0) continue;
        int hw = (int)lroundf(sqrtf(d));
        box(cx - hw, cy + dy, 2 * hw, 1);
    }
}

static double cost_f, cost_fmax, cost_d, cost_dmax, cost_t0;
static int cost_nf, cost_nd;
static void cost_log(void)
{
    double t = now();
    if (!cost_t0) cost_t0 = t;
    if (t - cost_t0 < 10) return;
    if (cost_nf)
        fprintf(stderr, "[subway] cost: frame %.2f ms avg %.2f max, draw %.2f ms avg %.2f max (%d/%d)\n",
                cost_f / cost_nf, cost_fmax, cost_nd ? cost_d / cost_nd : 0, cost_dmax, cost_nf, cost_nd);
    cost_f = cost_fmax = cost_d = cost_dmax = 0; cost_nf = cost_nd = 0; cost_t0 = t;
}
static void subway_draw2(void);
void subway_draw(void)
{
    if (!n_icons && !n_frames) return;
    double t0 = now();
    subway_draw2();
    double d = (now() - t0) * 1000;
    cost_d += d; cost_nd++; if (d > cost_dmax) cost_dmax = d;
}
static void subway_draw2(void)
{
    int n = n_icons;
    if ((!n && !n_frames) || !gl_resolve()) return;
    int fb = 0, sbox[4];
    float cc[4];
    unsigned char mask[4];
    gl.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fb);
    gl.GetIntegerv(GL_SCISSOR_BOX, sbox);
    gl.GetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    gl.GetBooleanv(GL_COLOR_WRITEMASK, mask);
    unsigned char sc = gl.IsEnabled(GL_SCISSOR_TEST), rd = gl_es2 ? 0 : gl.IsEnabled(GL_RASTERIZER_DISCARD);
    unsigned target = gl_es2 ? GL_FRAMEBUFFER : GL_DRAW_FRAMEBUFFER;
    if (fb != (int)glpresent_fb0()) gl.BindFramebuffer(target, glpresent_fb0());
    if (!sc) gl.Enable(GL_SCISSOR_TEST);
    if (rd) gl.Disable(GL_RASTERIZER_DISCARD);
    gl.ColorMask(1, 1, 1, 1);
    int nf = n_frames;
    double t = now();
    for (int i = 0; i < nf && i < 4; i++)
    {
        struct frame fr = frames[i];
        int x0 = fr.x0, y0 = fr.y0, x1 = fr.x1, y1 = fr.y1;
        if (fr.glow)
        {   // a pulsing glow: a wide soft ring, then a bright one
            float p = 0.5f + 0.5f * (float)sin(t * 4.0);
            gl.ClearColor(0.55f + 0.45f * p, 0.85f + 0.15f * p, 0.25f + 0.35f * p, 1);
            int g = 4;
            box(x0 - g, y0 - g, x1 - x0 + 2 * g, g); box(x0 - g, y1, x1 - x0 + 2 * g, g);
            box(x0 - g, y0, g, y1 - y0); box(x1, y0, g, y1 - y0);
            gl.ClearColor(1, 1, 1, 1);
            box(x0 - 2, y0 - 2, x1 - x0 + 4, 2); box(x0 - 2, y1, x1 - x0 + 4, 2);
            box(x0 - 2, y0, 2, y1 - y0); box(x1, y0, 2, y1 - y0);
        }
        else
        {   // the selection: a yellow outline with a dark edge
            gl.ClearColor(0.1f, 0.1f, 0.1f, 1);
            box(x0 - 4, y0 - 4, x1 - x0 + 8, 1); box(x0 - 4, y1 + 3, x1 - x0 + 8, 1);
            box(x0 - 4, y0 - 3, 1, y1 - y0 + 6); box(x1 + 3, y0 - 3, 1, y1 - y0 + 6);
            gl.ClearColor(1.f, 0.83f, 0.1f, 1);
            box(x0 - 3, y0 - 3, x1 - x0 + 6, 3); box(x0 - 3, y1, x1 - x0 + 6, 3);
            box(x0 - 3, y0, 3, y1 - y0); box(x1, y0, 3, y1 - y0);
        }
    }
    for (int i = 0; i < n && i < 8; i++)
    {
        struct icon ic = icons[i];
        if (ic.c == 's')
        {   // SELECT: a pill with the word
            int w = 44, h = 15, bx = ic.x - w / 2, by = ic.y - h / 2;
            gl.ClearColor(1, 1, 1, 1);
            box(bx + 2, by, w - 4, h); box(bx, by + 2, w, h - 4);
            gl.ClearColor(0.13f, 0.13f, 0.15f, 1);
            box(bx + 2, by + 1, w - 4, h - 2); box(bx + 1, by + 2, w - 2, h - 4);
            gl.ClearColor(1, 1, 1, 1);
            static const char word[] = "SELECT";
            for (int k = 0; k < 6; k++)
            {
                const char *g = glyph(word[k]);
                for (int r = 0; r < 7; r++)
                    for (int c = 0; c < 5; )
                    {
                        if (g[r * 5 + c] != 'X') { c++; continue; }
                        int l = 1;
                        while (c + l < 5 && g[r * 5 + c + l] == 'X') l++;
                        box(bx + 4 + k * 6 + c, by + 4 + r, l, 1);
                        c += l;
                    }
            }
            continue;
        }
        const char *g = glyph(ic.c);
        int bx = ic.x - 11, by = ic.y - 11;
        gl.ClearColor(1, 1, 1, 1);
        box(bx + 2, by, 18, 22); box(bx, by + 2, 22, 18);
        gl.ClearColor(0.13f, 0.13f, 0.15f, 1);
        box(bx + 3, by + 2, 16, 18); box(bx + 2, by + 3, 18, 16);
        if (!g) continue;
        gl.ClearColor(1, 1, 1, 1);
        int s = 2, x0 = ic.x - 5 * s / 2, y0 = ic.y - 7 * s / 2;
        // runs of a row, each grown down while the rows below have the same run
        unsigned char used[7][5] = { { 0 } };
        for (int r = 0; r < 7; r++)
            for (int c = 0; c < 5; )
            {
                if (g[r * 5 + c] != 'X' || used[r][c]) { c++; continue; }
                int l = 1;
                while (c + l < 5 && g[r * 5 + c + l] == 'X' && !used[r][c + l]) l++;
                int h = 1;
                for (;;)
                {
                    int rr = r + h, ok = rr < 7;
                    for (int k = 0; ok && k < l; k++) ok = g[rr * 5 + c + k] == 'X' && !used[rr][c + k];
                    if (ok && c > 0 && g[rr * 5 + c - 1] == 'X') ok = 0;           // the same run, not part of a wider one
                    if (ok && c + l < 5 && g[rr * 5 + c + l] == 'X') ok = 0;
                    if (!ok) break;
                    h++;
                }
                for (int a = 0; a < h; a++) for (int k = 0; k < l; k++) used[r + a][c + k] = 1;
                box(x0 + c * s, y0 + r * s, l * s, h * s);
                c += l;
            }
    }
    gl.ClearColor(cc[0], cc[1], cc[2], cc[3]);
    gl.ColorMask(mask[0], mask[1], mask[2], mask[3]);
    gl.Scissor(sbox[0], sbox[1], sbox[2], sbox[3]);
    if (rd) gl.Enable(GL_RASTERIZER_DISCARD);
    if (!sc) gl.Disable(GL_SCISSOR_TEST);
    if (fb) gl.BindFramebuffer(target, (unsigned)fb);
}

/* ---- the actions the pad asked for (UnityMain) ---------------------------------------------------- */
static void icons_saveme(void);
static void subway_nav(int dir) { if (dir >= 1 && dir <= 4) act_push(dir == 1 ? ACT_UP : dir == 2 ? ACT_DOWN : dir == 3 ? ACT_LEFT : ACT_RIGHT); }
static void *ui_instance(void)
{
    if (!m_ui_inst || (m_ui_has && !truth(m_ui_has, NULL))) return NULL;
    return call(m_ui_inst, NULL);
}

static void *cached_screen(const char *name)
{
    void *ui = ui_instance();
    return ui ? call1(m_ui_cache, ui, mstr(name)) : NULL;
}

static void celeb_continue(void);
static void boosts_action(int a);
static int boosts_close(void);
static void *m_revive, *m_skip_revive, *m_ui_close, *m_ui_back;
static void do_action(int a)
{
    static void *celeb_release;
    if (celeb_release)                                   // the release a frame after the press
    {
        void *m = omethod(celeb_release, "FingerReleased", 0);
        call(m, celeb_release);
        celeb_release = NULL;
    }
    if (a == ACT_NONE) return;
    void *ui = ui_instance();
    if (!ui) return;
    if (a == ACT_QUIT_OPEN)
    {
        void *r = NULL, *exc = NULL, *args[1] = { mstr("QuitApplicationPopup") };
        if (m_ui_push_popup) r = I.invoke(m_ui_push_popup, ui, args, &exc);
        (void)r;
        fprintf(stderr, "[subway] Start: quit popup%s\n", exc ? " (threw)" : "");
    }
    else if (a == ACT_YES || a == ACT_NO)
    {
        void *p = cached_screen("QuitApplicationPopup");
        void *m = omethod(p, a == ACT_YES ? "YesClicked" : "NoClicked", 0);
        fprintf(stderr, "[subway] quit popup: %s%s\n", a == ACT_YES ? "yes" : "no", m ? "" : " (no method)");
        call(m, p);
    }
    else if (a == ACT_CELEB) celeb_continue();
    else if (a == ACT_PW1 || a == ACT_PW2) pw_use(a == ACT_PW1 ? 1 : 2);
    else if (a == ACT_REVIVE) { fprintf(stderr, "[subway] X: save me\n"); call(m_revive, NULL); }
    else if (a == ACT_SKIP_REVIVE) { fprintf(stderr, "[subway] B: no save\n"); call(m_skip_revive, NULL); }
    else if (a == ACT_CLOSE && g_mode == M_BOOSTS && boosts_close()) { }
    else if (a == ACT_CLOSE)
    {
        void *exc = NULL, *args[1] = { mstr(g_popup) };
        if (g_popup[0] && m_ui_close) I.invoke(m_ui_close, ui, args, &exc);
        else if (m_ui_back) call(m_ui_back, ui);
        fprintf(stderr, "[subway] B: close %s\n", g_popup[0] ? g_popup : "(screen)");
    }
    else if (g_mode == M_NAV && a >= ACT_UP) nav_action(a);
    else if (g_mode == M_BOOSTS && (a == ACT_UP || a == ACT_DOWN || a == ACT_B_A || a == ACT_B_X)) boosts_action(a);
}

static void boosts_tick(int fresh);
static void pause_tick(int fresh);
static void front_icons(int fresh);
static void *ofield(void *obj, void *f);
static void *f_fs_start, *f_fs_me, *f_fs_shop, *f_fs_settings;
static void gameover_tick(int fresh);
static void saveme_tick(int fresh);
static void saver_init(void);
static float ft_r[4][4], go_r[3][4], pb_r[4];
static int ft_has[4], go_has[3], pb_has;
static void tap_center(const float *r) { pointer_tap((r[0] + r[2]) / 2 / scr_w, (r[1] + r[3]) / 2 / scr_h); }
static void tutorial_texts(void);
static int rect_of_comp(void *comp, float *r);
static void resolve_b19(void *img, void *ue);
static void pb_measure(void);
static void *f_ig_pause;
static void privacy_keep(void);
static void run_tick(int fresh);
static int pw_on[2];
static float pz_r[3][4];
static int pz_has[3];
static void misc_tick(int mode, const char *top);
static void subway_frame2(void);
void subway_frame(void)
{
    if (!g_on || g_state < 0) return;
    double t0 = now();
    subway_frame2();
    double d = (now() - t0) * 1000;
    cost_f += d; cost_nf++; if (d > cost_fmax) cost_fmax = d;
    cost_log();
}
static void subway_frame2(void)
{
    if (g_state > 0)
    {
        do_action(__atomic_exchange_n(&g_action, ACT_NONE, __ATOMIC_ACQ_REL));
        while (aq_r != __atomic_load_n(&aq_w, __ATOMIC_ACQUIRE)) { int a = aq[aq_r & 15]; aq_r++; do_action(a); }
    }
    double t = now();
    if (t - g_last < 0.1) return;
    g_last = t;
    if (!g_state && !(g_state = resolve())) return;
    if (g_state < 0) return;

    if (m_get_fps && m_set_fps)
    {
        void *r = call(m_get_fps, NULL);
        int cur = r ? *(int *)I.unbox(r) : -2;
        if (r && cur != fps_want)
        {
            void *exc = NULL, *args[1] = { &fps_want };
            I.invoke(m_set_fps, NULL, args, &exc);
            if (fps_logged++ < 10) fprintf(stderr, "[subway] targetFrameRate %d -> %d%s\n", cur, fps_want, exc ? " (threw)" : "");
        }
    }
    if (m_get_vs && m_set_vs)
    {
        void *r = call(m_get_vs, NULL);
        int cur = r ? *(int *)I.unbox(r) : 0, zero = 0;
        if (cur != 0)
        {
            void *exc = NULL, *args[1] = { &zero };
            I.invoke(m_set_vs, NULL, args, &exc);
            if (fps_logged++ < 10) fprintf(stderr, "[subway] vSyncCount %d -> 0%s\n", cur, exc ? " (threw)" : "");
        }
    }
    static double t_str;
    if (t - t_str > 1.0) { t_str = t; strings_frame(); }
    if (m_scr_h) { scr_h = integer(m_scr_h, NULL, scr_h); scr_w = integer(m_scr_w, NULL, scr_w); }

    int running = 0, paused = 0;
    void *game = truth(m_instantiated, NULL) ? call(m_instance, NULL) : NULL;
    if (game)
    {
        paused = truth(m_paused, game);
        void *st = call(m_state, game);
        running = !paused && st && (st == call(m_run, game) || st == call(m_jet, game) || st == call(m_pogo, game));
    }
    char top[64] = "", popup[64] = "";
    void *ui = ui_instance();
    if (ui)
    {
        cstr(call(m_ui_top, ui), top, sizeof top);
        if (truth(m_ui_popup_on, ui)) cstr(call(m_ui_popup, ui), popup, sizeof popup);
    }
    int mode = running ? M_RUN : paused && !popup[0] && strstr(top, "Pause") ? M_PAUSE
             : strstr(popup, "Quit") ? M_QUIT
             : strstr(popup, "Celebration") ? M_CELEB
             : strstr(popup, "SaveMe") ? M_SAVEME
             : strstr(popup, "Prize") ? M_NAV
             : strstr(popup, "Upgrade") ? M_BOOSTS
             : strstr(popup, "FacebookRewards") ? M_CLOSE
             : popup[0] ? M_NAV
             : strstr(top, "Celebration") ? M_CELEB
             : !strncmp(top, "Front", 5) ? M_FRONT                // FrontUI
             : !strncasecmp(top, "Gameover", 8) ? M_GAMEOVER      // GameoverUI
             : strstr(top, "Upgrade") ? M_BOOSTS
             : strstr(top, "Ingame") || !top[0] ? M_OTHER
             : M_NAV;
    static char last_top[64], last_popup[64];
    if (strcmp(top, last_top) || strcmp(popup, last_popup))
    {
        fprintf(stderr, "[subway] screen '%s' popup '%s'\n", top, popup);
        strcpy(last_top, top); strcpy(last_popup, popup);
    }
    snprintf(g_popup, sizeof g_popup, "%s", popup);
    snprintf(g_top, sizeof g_top, "%s", top);
    misc_tick(mode, top);
    if (mode == M_GAMEOVER) gameover_tick(mode != g_mode);
    else if (mode == M_QUIT) { static double tq; if (mode != g_mode || t - tq > 0.5) { tq = t; icons_quit(cached_screen("QuitApplicationPopup")); } }
    else if (mode == M_FRONT) front_icons(mode != g_mode);
    else if (mode == M_PAUSE) pause_tick(mode != g_mode);
    else if (mode == M_RUN) { if (mode != g_mode) { pb_measure(); tutorial_texts(); } run_tick(mode != g_mode); }
    else if (mode == M_SAVEME) saveme_tick(mode != g_mode);
    else if (mode == M_BOOSTS) boosts_tick(mode != g_mode);
    else if (mode == M_NAV) { const char *nm = popup[0] ? popup : top; nav_tick(mode != g_mode || strcmp(nm, g_navname), nm); }
    else n_icons = 0;
    if (mode != M_BOOSTS && mode != M_NAV) n_frames = 0;
    nav_back_check(mode, popup[0] ? popup : top);
    { static double tg; if (mode == M_GAMEOVER && g_mode != M_GAMEOVER) tg = t; if (mode == M_GAMEOVER && tg && t - tg > 0.8) { tg = 0; gameover_fixes(); } }
    if (mode == M_CLOSE && g_mode != M_CLOSE) act_push(ACT_CLOSE);     // Facebook's popups: away at once
    pointer_set_nav(mode != M_RUN && mode != M_NONE ? subway_nav : NULL);   // the pad's swipes only in the run
    if (mode != g_mode)
    {
        int on = 0; (void)paused;
        if (g_mode != M_NONE || !on) pointer_request(on);
        fprintf(stderr, "[subway] mode %s: pointer %s\n", mode_name[mode], on ? "on" : "off");
        g_mode = mode;
    }
}

int subway_key(int keycode, int down)
{
    static unsigned char taken[256];
    if (!g_on || g_state <= 0 || keycode < 0 || keycode > 255) return 0;
    if (!down) { int t = taken[keycode]; taken[keycode] = 0; return t; }
    int mode = g_mode, take = 0, act = ACT_NONE;
    int mouse = pointer_is_on();                         // the cursor (Select) keeps A and B
    switch (keycode)
    {
    case UP_KEYCODE_BUTTON_START:
        take = 1;
        fprintf(stderr, "[subway] Start (%s)\n", mode_name[mode]);
        if (mode == M_PAUSE) { if (pz_has[0]) tap_center(pz_r[0]); else pointer_tap(resume_x, resume_y); pointer_request(0); }
        else if (mode == M_RUN) { if (pb_has) tap_center(pb_r); else pointer_tap(pause_x, pause_y); }
        else if (mode == M_FRONT) act = ACT_QUIT_OPEN;
        else if (mode == M_QUIT) act = ACT_NO;
        break;
    case UP_KEYCODE_BUTTON_A:
        if (mouse) break;
        if (mode == M_BOOSTS) { take = 1; act = ACT_B_A; break; }
        if (mode == M_NAV) { take = 1; act = ACT_GN_A; break; }
        if (mode == M_FRONT) { take = 1; if (ft_has[0]) tap_center(ft_r[0]); else pointer_tap(0.5f, 0.6f); fprintf(stderr, "[subway] A: play\n"); }
        else if (mode == M_PAUSE)
        {
            take = 1;
            if (pz_has[0]) tap_center(pz_r[0]);
            else pointer_tap(resume_x, resume_y);
            fprintf(stderr, "[subway] A: resume\n");
        }
        else if (mode == M_GAMEOVER) { take = 1; if (go_has[0]) tap_center(go_r[0]); else pointer_tap(400 / 640.f, 437 / 480.f); fprintf(stderr, "[subway] A: Play\n"); }
        else if (mode == M_CELEB) { take = 1; act = ACT_CELEB; }
        else if (mode == M_QUIT) { take = 1; act = ACT_YES; }
        break;
    case UP_KEYCODE_BUTTON_B:
        if (mouse) break;
        if (mode == M_BOOSTS || mode == M_PRIZES || mode == M_CLOSE) { take = 1; act = ACT_CLOSE; break; }
        if (mode == M_SAVEME) { take = 1; act = ACT_SKIP_REVIVE; break; }
        if (mode == M_NAV) { take = 1; act = ACT_GN_B; break; }
        if (mode == M_GAMEOVER) { take = 1; if (go_has[1]) tap_center(go_r[1]); else pointer_tap(205 / 640.f, 437 / 480.f); fprintf(stderr, "[subway] B: Home\n"); }
        else if (mode == M_PAUSE && pz_has[1]) { take = 1; pointer_tap((pz_r[1][0] + pz_r[1][2]) / 2 / scr_w, (pz_r[1][1] + pz_r[1][3]) / 2 / scr_h); fprintf(stderr, "[subway] B: home\n"); }
        else if (mode == M_RUN && pw_on[1]) { take = 1; act = ACT_PW2; }
        else if (mode == M_QUIT) { take = 1; act = ACT_NO; }
        break;
    case UP_KEYCODE_BUTTON_X:
        if (mode == M_SAVEME) { take = 1; act = ACT_REVIVE; }
        else if (mode == M_BOOSTS) { take = 1; act = ACT_B_X; }
        else if (mode == M_FRONT && !mouse) { take = 1; if (ft_has[2]) tap_center(ft_r[2]); else pointer_tap(583 / 640.f, 440 / 480.f); fprintf(stderr, "[subway] X: shop\n"); }
        break;
    case UP_KEYCODE_DPAD_UP: case UP_KEYCODE_DPAD_DOWN: case UP_KEYCODE_DPAD_LEFT: case UP_KEYCODE_DPAD_RIGHT:
        if ((mode == M_BOOSTS || mode == M_NAV) && !mouse)
        { take = 1; act = keycode == UP_KEYCODE_DPAD_UP ? ACT_UP : keycode == UP_KEYCODE_DPAD_DOWN ? ACT_DOWN : keycode == UP_KEYCODE_DPAD_LEFT ? ACT_LEFT : ACT_RIGHT; }
        break;
    case UP_KEYCODE_BUTTON_L2: case UP_KEYCODE_BUTTON_R2:
        if (mode == M_NAV && !mouse) { take = 1; act = keycode == UP_KEYCODE_BUTTON_L2 ? ACT_GN_L : ACT_GN_R; }
        break;
    case UP_KEYCODE_BUTTON_SELECT:
        if (mode == M_FRONT) { take = 1; if (ft_has[3]) tap_center(ft_r[3]); else pointer_tap(612 / 640.f, 24 / 480.f); fprintf(stderr, "[subway] Select: settings\n"); }
        else if (mode == M_PAUSE && pz_has[2]) { take = 1; pointer_tap((pz_r[2][0] + pz_r[2][2]) / 2 / scr_w, (pz_r[2][1] + pz_r[2][3]) / 2 / scr_h); fprintf(stderr, "[subway] Select: settings (pause)\n"); }
        break;
    case UP_KEYCODE_BUTTON_Y:
        if (mode == M_GAMEOVER) { take = 1; if (go_has[2]) tap_center(go_r[2]); else pointer_tap(282 / 640.f, 437 / 480.f); fprintf(stderr, "[subway] Y: Boosts\n"); }
        else if (mode == M_FRONT) { take = 1; if (ft_has[1]) tap_center(ft_r[1]); else pointer_tap(340 / 640.f, 450 / 480.f); fprintf(stderr, "[subway] Y: Me\n"); }
        else if (mode == M_RUN && pw_on[0]) { take = 1; act = ACT_PW1; }
        break;
    }
    if (act) act_push(act);
    taken[keycode] = take;
    return take;
}

/* ---- build 7: the rest of the menus on the pad ---------------------------------------------------- */
// UnityEngine and NGUI, through mono
static struct {
    void *find_all, *obj_name, *go_active, *go_setactive, *go_send, *go_tr, *comp_tr;
    void *tr_count, *tr_child, *tr_parent, *tr_pos, *tr_scale, *abs_bounds;
    void *sv_move, *sv_restrict, *sv_panel, *panel_corners, *table_repos, *coll_enabled;
} U;
static void *k_helper, *k_upscreen, *k_celeb, *k_fbpopup, *k_pinfo;
static void *t_helper, *t_dc, *t_bundle, *t_fbbtn, *t_fbon, *t_fboff, *t_savebtn;   // System.Type objects
static void *f_h_buy, *f_us_table, *f_us_drag, *m_h_click, *m_h_state;
static void *f_c_open, *f_c_skip, *f_c_wait, *f_c_skipwait;
static void *m_fb_deliver, *m_pi_inst, *m_pi_fbchar, *m_pi_fb, *m_pi_fbpack;

static void *type_of(void *k) { return k && I.type_obj && I.class_type ? I.type_obj(I.domain_get(), I.class_type(k)) : NULL; }

static void resolve_ui(void *img, void *ue)
{
    void *ob = ue ? I.class_from_name(ue, "UnityEngine", "Object") : NULL;
    void *go = ue ? I.class_from_name(ue, "UnityEngine", "GameObject") : NULL;
    void *co = ue ? I.class_from_name(ue, "UnityEngine", "Component") : NULL;
    void *tr = ue ? I.class_from_name(ue, "UnityEngine", "Transform") : NULL;
    void *cl = ue ? I.class_from_name(ue, "UnityEngine", "Collider") : NULL;
    if (ob) { U.find_all = I.method(ob, "FindObjectsOfType", 1); U.obj_name = I.method(ob, "get_name", 0); }
    if (go) { U.go_active = I.method(go, "get_activeInHierarchy", 0); U.go_setactive = I.method(go, "SetActive", 1);
              U.go_send = I.method(go, "SendMessage", 1); U.go_tr = I.method(go, "get_transform", 0); }
    if (co) U.comp_tr = I.method(co, "get_transform", 0);
    if (tr) { U.tr_count = I.method(tr, "get_childCount", 0); U.tr_child = I.method(tr, "GetChild", 1);
              U.tr_parent = I.method(tr, "get_parent", 0); U.tr_pos = I.method(tr, "get_position", 0);
              U.tr_scale = I.method(tr, "get_lossyScale", 0); }
    if (cl) U.coll_enabled = I.method(cl, "get_enabled", 0);
    void *k;
    if ((k = I.class_from_name(img, "", "NGUIMath"))) U.abs_bounds = I.method(k, "CalculateAbsoluteWidgetBounds", 1);
    if ((k = I.class_from_name(img, "", "UIScrollView"))) { U.sv_move = I.method(k, "MoveRelative", 1); U.sv_restrict = I.method(k, "RestrictWithinBounds", 1); U.sv_panel = I.method(k, "get_panel", 0); }
    if ((k = I.class_from_name(img, "", "UIPanel"))) U.panel_corners = I.method(k, "get_worldCorners", 0);
    if ((k = I.class_from_name(img, "", "UITable"))) U.table_repos = I.method(k, "Reposition", 0);
    void *ui = I.class_from_name(img, "", "UIScreenController");
    if (ui) { m_ui_close = I.method(ui, "CloseActivePopups", 1); m_ui_back = I.method(ui, "BackToPrevious", 0); }

    k_helper = I.class_from_name(img, "UI", "UpgradeHelper");
    if (k_helper) { f_h_buy = I.field(k_helper, "buyButton"); m_h_click = I.method(k_helper, "OnClick", 0); m_h_state = I.method(k_helper, "get_animState", 0); }
    k_upscreen = I.class_from_name(img, "UI.Screens", "UpgradeScreen");
    if (k_upscreen) { f_us_table = I.field(k_upscreen, "_table"); f_us_drag = I.field(k_upscreen, "_parentDragPanel"); }
    t_helper = type_of(k_helper);
    t_dc = type_of(I.class_from_name(img, "UI", "DoubleCoinUpgradeHelper"));
    t_bundle = type_of(I.class_from_name(img, "", "BundlePurchaseButton"));
    t_fbbtn = type_of(I.class_from_name(img, "UI", "FacebookRewardsButton"));
    t_fbon = type_of(I.class_from_name(img, "", "FacebookLoginButtonOnline"));
    t_fboff = type_of(I.class_from_name(img, "", "FacebookLoginButtonOffline"));
    void *sb = I.class_from_name(img, "", "SaveMeButton"), *sc = I.class_from_name(img, "", "SaveMeCancelButton");
    t_savebtn = type_of(sb);
    if (sb) m_revive = I.method(sb, "RevivePlayer", 0);
    if (sc) m_skip_revive = I.method(sc, "CloseSaveMe", 0);
    k_celeb = I.class_from_name(img, "", "CelebrationPopup");
    if (k_celeb) { f_c_open = I.field(k_celeb, "openButtonCollider"); f_c_skip = I.field(k_celeb, "skipButtonCollider");
                   f_c_wait = I.field(k_celeb, "isWaitingForInput"); f_c_skipwait = I.field(k_celeb, "skipWaitBackButtonPressed"); }
    k_fbpopup = I.class_from_name(img, "UI.Screens", "FacebookRewardsPopup");
    if (k_fbpopup) m_fb_deliver = I.method(k_fbpopup, "DeliverRemainingFacebookRewards", 0);
    k_pinfo = I.class_from_name(img, "", "PlayerInfo");
    if (k_pinfo) { m_pi_inst = I.method(k_pinfo, "get_Instance", 0); m_pi_fbchar = I.method(k_pinfo, "get_hasPayedOutFacebookCharacter", 0);
                   m_pi_fb = I.method(k_pinfo, "get_hasPayedOutFacebook", 0); m_pi_fbpack = I.method(k_pinfo, "get_hasPayedOutFacebookPack", 0); }
    resolve_menus(img, ue);
    fprintf(stderr, "[subway] menus: unity %s, boosts %s, save me %s, celebration %s, facebook %s\n",
            U.find_all && U.go_send && U.abs_bounds && U.tr_child ? "yes" : "no",
            f_h_buy && f_us_table && m_h_click && m_h_state && t_helper ? "yes" : "no",
            m_revive && m_skip_revive ? "yes" : "no",
            f_c_open && f_c_skip && f_c_wait && f_c_skipwait ? "yes" : "no",
            m_fb_deliver && m_pi_fbchar ? "yes" : "no");
}

static int arr_len(void *a) { return a ? (int)*(uint32_t *)((char *)a + 12) : 0; }
static void *arr_at(void *a, int i) { return ((void **)((char *)a + 16))[i]; }
static void *find_all(void *type) { return type && U.find_all ? call1(U.find_all, NULL, type) : NULL; }
static void *go_of(void *comp) { return comp ? call(m_get_go, comp) : NULL; }
static int active(void *go) { return go && truth(U.go_active, go); }
static void name_of(void *obj, char *out, int n) { cstr(obj ? call(U.obj_name, obj) : NULL, out, n); }
static void click(void *go, const char *what)
{
    if (!go || !U.go_send) return;
    fprintf(stderr, "[subway] click %s...\n", what);
    fflush(stderr);
    void *exc = NULL, *args[1] = { mstr("OnClick") };
    I.invoke(U.go_send, go, args, &exc);
    fprintf(stderr, "[subway] click %s%s\n", what, exc ? " (threw)" : "");
}
static int bfield(void *obj, void *f)
{
    uint8_t v = 0;
    if (obj && f && I.field_get) I.field_get(obj, f, &v);
    return v;
}
static void *ofield(void *obj, void *f)
{
    void *v = NULL;
    if (obj && f && I.field_get) I.field_get(obj, f, &v);
    return v;
}

// where everything under a transform (its NGUI widgets) is on the screen: x0 y0 x1 y1, y from the top
static int tr_rect(void *tr, float *r)
{
    if (!tr || !U.abs_bounds || !m_w2s || !m_find_cam || !m_get_layer) return 0;
    void *b = call1(U.abs_bounds, NULL, tr);
    if (!b) return 0;
    float bb[6];
    memcpy(bb, I.unbox(b), sizeof bb);                    // Bounds: center, extents
    if (bb[3] <= 0 && bb[4] <= 0) return 0;
    void *go = go_of(tr);
    int layer = go ? integer(m_get_layer, go, -1) : -1;
    void *cam = layer >= 0 ? call1(m_find_cam, NULL, &layer) : NULL;
    if (!cam) return 0;
    float lo[3] = { bb[0] - bb[3], bb[1] - bb[4], bb[2] }, hi[3] = { bb[0] + bb[3], bb[1] + bb[4], bb[2] };
    void *p = call1(m_w2s, cam, lo), *q = p ? NULL : NULL;
    if (!p) return 0;
    float a[3], c[3];
    memcpy(a, I.unbox(p), sizeof a);
    q = call1(m_w2s, cam, hi);
    if (!q) return 0;
    memcpy(c, I.unbox(q), sizeof c);
    r[0] = fminf(a[0], c[0]); r[2] = fmaxf(a[0], c[0]);
    r[1] = scr_h - fmaxf(a[1], c[1]); r[3] = scr_h - fminf(a[1], c[1]);
    return 1;
}

// the first active descendant (depth first, up to depth) whose name has one of the words (any case)
static void *find_named(void *tr, const char *const *words, int depth)
{
    if (!tr || depth < 0) return NULL;
    int n = integer(U.tr_count, tr, 0);
    for (int i = 0; i < n && i < 64; i++)
    {
        void *c = call1(U.tr_child, tr, &i);
        void *go = go_of(c);
        if (!active(go)) continue;
        char nm[64];
        name_of(go, nm, sizeof nm);
        for (char *p = nm; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
        for (int w = 0; words[w]; w++) if (strstr(nm, words[w])) return c;
        void *r = find_named(c, words, depth - 1);
        if (r) return r;
    }
    return NULL;
}

// a look at a screen's tree in the log (once per screen): names and places, to aim the next build
static void dump_tree(void *tr, int depth, int *lines)
{
    if (!tr || depth > 5 || *lines > 80) return;
    int n = integer(U.tr_count, tr, 0);
    for (int i = 0; i < n && i < 40 && *lines <= 80; i++)
    {
        void *c = call1(U.tr_child, tr, &i);
        void *go = go_of(c);
        if (!active(go)) continue;
        char nm[64];
        float r[4] = { 0 };
        name_of(go, nm, sizeof nm);
        int has = depth < 3 && tr_rect(c, r);
        fprintf(stderr, "[subway]   %*s%s %s%.0f,%.0f-%.0f,%.0f\n", depth * 2, "", nm, has ? "" : "(no widgets) ", r[0], r[1], r[2], r[3]);
        (*lines)++;
        dump_tree(c, depth + 1, lines);
    }
}

/* ---- Celebration (new high score, mystery boxes): A does what its back key does ------------------- */
static void celeb_continue(void)
{
    void *p = cached_screen("CelebrationPopup");
    if (!p) { fprintf(stderr, "[subway] A: no CelebrationPopup\n"); return; }
    void *open = ofield(p, f_c_open), *skip = ofield(p, f_c_skip);
    if (open && truth(U.coll_enabled, open))
    {
        call(omethod(p, "FingerPressed", 0), p);
        call(omethod(p, "FingerReleased", 0), p);
        fprintf(stderr, "[subway] A: open\n");
    }
    else if (skip && truth(U.coll_enabled, skip)) { call(omethod(p, "SkipNow", 0), p); fprintf(stderr, "[subway] A: skip\n"); }
    else if (bfield(p, f_c_wait))
    {
        uint8_t one = 1;
        if (I.field_set) I.field_set(p, f_c_skipwait, &one);
        fprintf(stderr, "[subway] A: continue\n");
    }
    else fprintf(stderr, "[subway] A: celebration busy\n");
}

/* ---- Save me: X buys the revive (keys), its letter under the button -------------------------------- */
/* ---- Save me: X buys the revive; its letter under the button, at a fixed place (nothing looked up) -- */
static void icons_saveme(void)
{
    icons[0] = (struct icon){ 318, 276, 'X' };          // the button is at 252,197-384,262 (640x480)
    n_icons = 1;
}

/* ---- Facebook: the login rewards paid out once, as if logged in; its popup closed when it shows ---- */
static void misc_tick(int mode, const char *top)
{
    static int fb_done;
    (void)top;
    if (fb_done || !(mode == M_FRONT || mode == M_GAMEOVER) || !m_fb_deliver || !m_pi_inst || !I.object_new) return;
    fb_done = 1;
    void *pi = call(m_pi_inst, NULL);
    if (pi && (!truth(m_pi_fb, pi) || !truth(m_pi_fbpack, pi) || !truth(m_pi_fbchar, pi)))
    {
        void *o = I.object_new(I.domain_get(), k_fbpopup);    // the method reads nothing of its object
        void *exc = NULL;
        I.invoke(m_fb_deliver, o, NULL, &exc);
        fprintf(stderr, "[subway] facebook rewards paid out%s\n", exc ? " (threw)" : "");
    }
    else fprintf(stderr, "[subway] facebook rewards: already paid\n");
}

/* ---- Boosts: the list on the d-pad -----------------------------------------------------------------
   Nothing here runs every frame: the screen's objects come from its own fields (no searches), places
   are measured when the screen opens and for a moment after each button, and the game is driven by
   taps where its buttons are (what a finger does), never by calling its code from here.            */
static void *f_us_cached, *f_us_bundles, *f_us_fbbtn;
static void *b_scr, *b_items[48], *b_sel_obj, *b_close, *b_prize;
static int b_n, b_sel, b_clip_ok, b_strips, b_open;
static float b_clip[4];
static double b_t_entry, b_t_busy, b_t_meas;

static void boosts_fields(void)
{
    static int done;
    if (done++ || !k_upscreen) return;
    f_us_cached = I.field(k_upscreen, "cachedUpgradeHelpers");
    f_us_bundles = I.field(k_upscreen, "_bundlesButton");
    f_us_fbbtn = I.field(k_upscreen, "_facebookRewardsButton");
}

static float world_y(void *comp)
{
    void *p = call(U.tr_pos, call(U.comp_tr, comp));
    return p ? ((float *)I.unbox(p))[1] : 0;
}

// the buys for real money (double coins "000", bundles) and Facebook's button: out of the list
static void boosts_strip(void)
{
    void *table = ofield(b_scr, f_us_table);
    void *ttr = table ? call(U.comp_tr, table) : NULL;
    int n = 0;
    void *gos[2] = { ofield(b_scr, f_us_bundles), ofield(b_scr, f_us_fbbtn) };   // GameObjects
    for (int k = 0; k < 2; k++)
        if (active(gos[k])) { uint8_t no = 0; call1(U.go_setactive, gos[k], &no); n++; }
    int cnt = ttr ? integer(U.tr_count, ttr, 0) : 0;
    for (int i = 0; i < cnt && i < 64; i++)
    {
        void *go = go_of(call1(U.tr_child, ttr, &i));
        char nm[16];
        if (!active(go)) continue;
        name_of(go, nm, sizeof nm);
        if (strcmp(nm, "000")) continue;
        uint8_t no = 0;
        call1(U.go_setactive, go, &no);
        n++;
    }
    // the shop's footer: no "earn coins" (offers) and no coin store (real money)
    void *foot = t_footer ? children(b_scr, t_footer) : NULL;
    if (arr_len(foot))
    {
        void *ft = arr_at(foot, 0);
        void *labs[2] = { ofield(ft, f_ft_earn), ofield(ft, f_ft_store) };
        for (int k = 0; k < 2; k++)
        {
            void *tr = labs[k] ? call(U.comp_tr, labs[k]) : NULL;
            for (int up = 0; tr && up < 3; up++, tr = call(U.tr_parent, tr))
            {   // the button: the first one up from the label with a collider of its own
                void *cs = children(tr, t_collider);
                if (arr_len(cs) == 1 && go_of(arr_at(cs, 0)) == go_of(tr))
                {
                    if (active(go_of(tr))) { hide_go(go_of(tr), k ? "coin store" : "earn coins"); n++; }
                    break;
                }
            }
        }
    }
    if (n) { if (table) call(U.table_repos, table); fprintf(stderr, "[subway] boosts: %d real-money/facebook element(s) removed\n", n); }
}

// the items, from the screen's own list (List<UpgradeHelper>: _items at 8, _size at 12), top to bottom
static void boosts_items(void)
{
    void *list = ofield(b_scr, f_us_cached);
    b_n = 0;
    if (!list) return;
    void *arr = *(void **)((char *)list + 8);
    int size = *(int *)((char *)list + 12);
    if (!arr || size < 0 || size > 64 || size > arr_len(arr)) { fprintf(stderr, "[subway] boosts: list unreadable\n"); return; }
    float y[48];
    for (int i = 0; i < size && b_n < 48; i++)
    {
        void *h = arr_at(arr, i);
        if (h && active(go_of(h))) { b_items[b_n] = h; y[b_n] = world_y(h); b_n++; }
    }
    for (int i = 1; i < b_n; i++)
        for (int j = i; j > 0 && y[j] > y[j - 1]; j--)
        { float t = y[j]; y[j] = y[j - 1]; y[j - 1] = t; void *o = b_items[j]; b_items[j] = b_items[j - 1]; b_items[j - 1] = o; }
    int found = -1;
    for (int i = 0; i < b_n; i++) if (b_items[i] == b_sel_obj) found = i;
    b_sel = found >= 0 ? found : b_sel >= b_n ? b_n - 1 : b_sel < 0 ? 0 : b_sel;
    b_sel_obj = b_n ? b_items[b_sel] : NULL;
}

static int expanded(void *h) { int s = h ? integer(m_h_state, h, 0) : 0; return s == 1 || s == 2; }

static void boosts_clip(void)
{
    void *sv = ofield(b_scr, f_us_drag);
    void *panel = sv ? call(U.sv_panel, sv) : NULL;
    float c[4] = { 0, 0, (float)scr_w, (float)scr_h };
    void *arr = panel && U.panel_corners ? call(U.panel_corners, panel) : NULL;
    void *go = go_of(panel);
    int layer = go ? integer(m_get_layer, go, -1) : -1;
    void *cam = layer >= 0 ? call1(m_find_cam, NULL, &layer) : NULL;
    if (arr && cam && arr_len(arr) == 4)
    {
        float *v = (float *)((char *)arr + 16), xs[4], ys[4];
        int i;
        for (i = 0; i < 4; i++)
        {
            void *p = call1(m_w2s, cam, v + 3 * i);
            if (!p) break;
            float *q = (float *)I.unbox(p);
            xs[i] = q[0]; ys[i] = scr_h - q[1];
        }
        if (i == 4) { c[0] = fminf(xs[0], xs[1]); c[2] = fmaxf(xs[2], xs[3]); c[1] = fminf(ys[1], ys[2]); c[3] = fmaxf(ys[0], ys[3]); }
    }
    memcpy(b_clip, c, sizeof c);
    b_clip_ok = 1;
    fprintf(stderr, "[subway] boosts: list area %.0f,%.0f-%.0f,%.0f\n", c[0], c[1], c[2], c[3]);
}

static void scroll_into_view(float *r)
{
    void *sv = ofield(b_scr, f_us_drag);
    if (!sv || !U.sv_move) return;
    float dy = 0, m = 6;
    if (r[3] > b_clip[3] - m) dy = r[3] - (b_clip[3] - m);          // below: content up
    if (r[1] < b_clip[1] + m) dy = r[1] - (b_clip[1] + m);          // above: content down
    if (r[3] - r[1] > b_clip[3] - b_clip[1]) dy = r[1] - (b_clip[1] + m);
    if (fabsf(dy) < 1) return;
    void *b = call1(U.abs_bounds, NULL, call(U.comp_tr, b_sel_obj));
    void *sc = call(U.tr_scale, call(U.comp_tr, sv));
    if (!b || !sc) return;
    float wh = ((float *)I.unbox(b))[4] * 2, ls = ((float *)I.unbox(sc))[1], sh = r[3] - r[1];
    if (sh < 1 || ls == 0) return;
    float v[3] = { 0, dy * (wh / sh) / ls, 0 };
    call1(U.sv_move, sv, v);
    uint8_t no = 0;
    call1(U.sv_restrict, sv, &no);
}

// where the selection, its buy button, its prizes button and the close button are; sets the drawing
static float b_r[4], b_buy_r[4], b_prz_r[4], b_cls_r[4];
static int b_has_r, b_has_buy, b_has_prz, b_has_cls;
static void boosts_measure(void)
{
    if (!b_clip_ok) boosts_clip();
    if (!b_has_cls && b_close) b_has_cls = tr_rect(b_close, b_cls_r);
    b_has_r = b_sel_obj && tr_rect(call(U.comp_tr, b_sel_obj), b_r);
    b_open = expanded(b_sel_obj);
    b_has_buy = b_has_prz = 0;
    if (b_open)
    {
        void *buy = ofield(b_sel_obj, f_h_buy);                // a BuyButtonIngame (a component)
        b_has_buy = buy && active(go_of(buy)) && tr_rect(call(U.comp_tr, buy), b_buy_r);
        b_has_prz = b_has_buy && prize_rect(b_sel_obj, b_buy_r, b_prz_r);
    }
    int nf = 0, ni = 0;
    const float *c = b_clip;
    if (b_has_r)
    {
        float k[4] = { fmaxf(b_r[0], c[0]), fmaxf(b_r[1], c[1]), fminf(b_r[2], c[2]), fminf(b_r[3], c[3]) };
        if (k[2] > k[0] && k[3] > k[1])
        {
            frames[nf++] = (struct frame){ (short)k[0], (short)k[1], (short)k[2], (short)k[3], 0 };
            icons[ni++] = (struct icon){ (short)(k[2] - 14), (short)(k[3] - 14), 'A' };
        }
    }
    if (b_has_buy && b_buy_r[1] >= c[1] && b_buy_r[3] <= c[3])
        frames[nf++] = (struct frame){ (short)b_buy_r[0], (short)b_buy_r[1], (short)b_buy_r[2], (short)b_buy_r[3], 1 };
    if (b_has_prz && b_prz_r[3] <= c[3] && b_prz_r[1] >= c[1])
        icons[ni++] = (struct icon){ (short)(b_prz_r[2] - 4), (short)(b_prz_r[3] - 4), 'X' };
    if (b_has_cls && !g_popup[0]) icons[ni++] = (struct icon){ (short)(b_cls_r[0] + 6), (short)(b_cls_r[3] - 6), 'B' };
    else if (b_has_cls) icons[ni++] = (struct icon){ (short)(b_cls_r[0] - 16), (short)((b_cls_r[1] + b_cls_r[3]) / 2), 'B' };
    n_frames = nf;
    n_icons = ni;
}

static void tap_rect(const float *r, const char *what)
{
    float x = (r[0] + r[2]) / 2, y = (r[1] + r[3]) / 2;
    fprintf(stderr, "[subway] boosts: tap %s at %.0f,%.0f\n", what, x, y);
    pointer_tap(x / scr_w, y / scr_h);
}

// every frame in the boosts screen: only clocks, unless the screen just opened or a button was pressed
static void label_of(void *comp, char *out, int n);
static void lower(char *s);
static void boosts_tick(int fresh)
{
    double t = now();
    if (fresh)
    {
        boosts_fields();
        b_scr = cached_screen(g_popup[0] ? g_popup : g_top);
        b_sel = 0; b_sel_obj = NULL; b_close = NULL; b_prize = NULL; b_clip_ok = 0; b_strips = 0;
        b_has_cls = 0; n_frames = 0; n_icons = 0; b_n = 0;
        b_t_entry = t; b_t_busy = t + 1.2; b_t_meas = 0;
        if (!b_scr) fprintf(stderr, "[subway] boosts: no screen object for '%s'\n", g_popup);
        return;
    }
    if (!b_scr) return;
    // the list is filled as the screen opens: clean it twice, then the items and the close button once
    if (b_strips < 2 && t - b_t_entry > (b_strips ? 1.0 : 0.3))
    {
        b_strips++;
        boosts_strip();
        boosts_items();
        if (!b_close && !g_popup[0])
        {   // a whole screen (the shop): its Menu button, and no Earn coins / Store (real money)
            void *cs = children(b_scr, t_collider);
            for (int i = 0; i < arr_len(cs); i++)
            {
                void *c = arr_at(cs, i), *go = go_of(c);
                char nm[32], tx[40];
                name_of(go, nm, sizeof nm); lower(nm);
                label_of(c, tx, sizeof tx); lower(tx);
                if (!b_close && (!strcmp(nm, "backbutton") || !strcmp(tx, "menu"))) b_close = call(U.comp_tr, c);
                if ((strstr(tx, "earn coins") || !strcmp(tx, "store")) && active(go)) hide_go(go, tx);
            }
        }
        if (!b_close && !g_popup[0] && t_footer)
        {   // a whole screen (the shop): its footer's Menu button
            void *foot = children(b_scr, t_footer);
            void *lab = arr_len(foot) ? ofield(arr_at(foot, 0), f_ft_menu) : NULL;
            void *tr = lab ? call(U.comp_tr, lab) : NULL;
            for (int up = 0; tr && up < 3; up++, tr = call(U.tr_parent, tr))
            {
                void *cs = children(tr, t_collider);
                if (arr_len(cs) == 1 && go_of(arr_at(cs, 0)) == go_of(tr)) { b_close = tr; break; }
            }
            fprintf(stderr, "[subway] boosts: footer menu button %s\n", b_close ? "found" : "not found");
        }
        if (!b_close)
        {
            static const char *const close_words[] = { "close", "exit", "menubutton", "backbutton", NULL };
            b_close = find_named(call(U.comp_tr, b_scr), close_words, 6);
            fprintf(stderr, "[subway] boosts: %d items, close button %s\n", b_n, b_close ? "found" : "not found");
        }
        b_clip_ok = 0; b_has_cls = 0;
        b_t_busy = t + 0.6;
    }
    if (t < b_t_busy && t - b_t_meas > 0.1) { b_t_meas = t; boosts_measure(); }
}

static void boosts_action(int a)
{
    if (!b_scr) return;
    double t = now();
    boosts_items();
    if (!b_n) return;
    if (a == ACT_UP || a == ACT_DOWN)
    {
        int to = b_sel + (a == ACT_DOWN ? 1 : -1);
        if (to < 0 || to >= b_n) return;
        b_sel = to; b_sel_obj = b_items[to]; b_prize = NULL;
        float r[4];
        if (tr_rect(call(U.comp_tr, b_sel_obj), r)) scroll_into_view(r);
        fprintf(stderr, "[subway] boosts: item %d of %d\n", b_sel + 1, b_n);
    }
    else if (a == ACT_B_A)
    {
        boosts_measure();
        if (!b_open && b_has_r) tap_rect(b_r, "item");
        else if (b_open && b_has_buy) tap_rect(b_buy_r, "buy");
    }
    else if (a == ACT_B_X)
    {
        boosts_measure();
        if (b_open && b_has_prz) tap_rect(b_prz_r, "view prizes");
    }
    b_t_busy = t + 1.2;
    b_t_meas = 0;
}

// B: a tap on the screen's own close button when it was found (what a finger does)
static int boosts_close(void)
{
    if (!b_scr || !b_has_cls) return 0;
    tap_rect(b_cls_r, "close");
    return 1;
}

/* ---- build 10: every other menu on the pad ---------------------------------------------------------
   One navigator for the game's NGUI screens and popups: what can be pressed on a screen are its
   colliders (NGUI's buttons), listed once when the screen opens and again just after a button, never
   every frame. The d-pad moves an outline between them by their places on the screen (scrolling a
   list when the next one is out of its view), A taps the one outlined where it is, B is Android's
   back key (the game's own back for that screen). A few screens get their own rules (characters,
   awards, settings, the privacy note).                                                              */
static void *(*desc_new)(const char *, int);
static void *(*desc_search)(void *, void *);
static void (*desc_free)(void *);
static void *m_children, *m_coll_bounds, *m_label_text;
static void *t_collider, *t_scrollview, *t_label, *t_awardcell, *t_shifter_btn;
static void *f_cs_select, *f_cs_shifter, *f_aw_collect, *f_bs_select, *f_bs_shifter, *g_f_select, *g_f_shifter;
static void *m_lab_maxlines;
static void *f_rect_upd, *m_lab_getov, *t_tut, *f_tut_text;
static void *f_pz[3], *m_sp_inst, *m_sp_click, *m_sp_act[2], *f_sp_btn[2];
static void *f_sp_fbin, *f_sp_fbout, *f_sp_support, *f_sp_contact, *f_sp_topRun, *f_sp_messages, *f_sp_table;
static void *f_pp_yes, *f_pp_desc, *f_pp_sub, *m_lab_overflow, *m_w_width, *m_w_setwidth;
static int pp_fixed, pp_resets, pp_fs;
static float pp_est;
static void *m_lab_fsize, *m_lab_setfsize, *m_w_pivot, *m_w_height, *m_w_setheight, *m_tr_setpos, *t_widget;

static void *method_sig(void *k, const char *d)
{
    if (!k || !desc_new) return NULL;
    void *dd = desc_new(d, 1);
    void *m = dd ? desc_search(dd, k) : NULL;
    if (dd) desc_free(dd);
    return m;
}

static void resolve_menus(void *img, void *ue)
{
    void *h = mono_runtime_lib();
    *(void **)&desc_new = so_dlsym(h, "mono_method_desc_new");
    *(void **)&desc_search = so_dlsym(h, "mono_method_desc_search_in_class");
    *(void **)&desc_free = so_dlsym(h, "mono_method_desc_free");
    void *co = ue ? I.class_from_name(ue, "UnityEngine", "Component") : NULL;
    void *cl = ue ? I.class_from_name(ue, "UnityEngine", "Collider") : NULL;
    m_children = method_sig(co, "UnityEngine.Component:GetComponentsInChildren(System.Type,bool)");
    if (cl) m_coll_bounds = I.method(cl, "get_bounds", 0);
    t_collider = type_of(cl);
    t_scrollview = type_of(I.class_from_name(img, "", "UIScrollView"));
    void *lab = I.class_from_name(img, "", "UILabel");
    t_label = type_of(lab);
    if (lab) m_label_text = I.method(lab, "get_text", 0);
    void *k;
    if ((k = I.class_from_name(img, "UI.Screens", "CharacterScreen")))
    { f_cs_select = I.field(k, "_characterSelectButton"); f_cs_shifter = I.field(k, "_characterThemeShifter"); }
    if ((k = I.class_from_name(img, "", "UIRect"))) f_rect_upd = I.field(k, "updateAnchors");
    resolve_b19(img, ue);
    if ((k = I.class_from_name(img, "", "UILabel"))) m_lab_getov = I.method(k, "get_overflowMethod", 0);
    if ((k = I.class_from_name(img, "", "TutorialEvent"))) { t_tut = type_of(k); f_tut_text = I.field(k, "text"); }
    if ((k = I.class_from_name(img, "", "ShopFooter")))
    { t_footer = type_of(k); f_ft_earn = I.field(k, "earnCoinsButtonLabel"); f_ft_store = I.field(k, "storeButtonLabel"); f_ft_menu = I.field(k, "menuButtonLabel"); }
    if ((k = I.class_from_name(img, "", "FrontScreen")))
    { f_fs_anchor[0] = I.field(k, "bottomCenter"); f_fs_anchor[1] = I.field(k, "topRight"); f_fs_anchor[2] = I.field(k, "bottomRight"); }
    if ((k = I.class_from_name(img, "", "PauseScreen")))
    { f_pz[0] = I.field(k, "resumeButtonLabel"); f_pz[1] = I.field(k, "homeButtonLabel"); f_pz[2] = I.field(k, "settingsButtonLabel"); }
    if ((k = I.class_from_name(img, "", "SlideinPowerupHelper")))
    {
        m_sp_inst = I.method(k, "get_Instance", 0); m_sp_click = I.method(k, "SlideinPowerupClicked", 1);
        m_sp_act[0] = I.method(k, "ScoreboosterButtonIsActive", 0); m_sp_act[1] = I.method(k, "HeadstartButtonIsActive", 0);
        f_sp_btn[0] = I.field(k, "powerup1Button"); f_sp_btn[1] = I.field(k, "powerup2Button");
    }
    if ((k = I.class_from_name(img, "", "BoardScreen")))
    { f_bs_select = I.field(k, "_hoverboardSelectButton"); f_bs_shifter = I.field(k, "_hoverboardThemeShifter"); }
    if ((k = I.class_from_name(img, "UI", "AwardCellHelper"))) { t_awardcell = type_of(k); f_aw_collect = I.field(k, "_collectButtonParent"); }
    if ((k = I.class_from_name(img, "UI.Screens", "SettingsPopup")))
    {
        f_sp_fbin = I.field(k, "logInFBButton"); f_sp_fbout = I.field(k, "logOutFBButton");
        f_sp_support = I.field(k, "supportButton"); f_sp_contact = I.field(k, "contactInfo");
        f_sp_topRun = I.field(k, "topRunChallengersButton"); f_sp_messages = I.field(k, "messagesButton");
        f_sp_table = I.field(k, "table");
    }
    if ((k = I.class_from_name(img, "UI.Popups", "PrivacyPolicyPopUp"))) { f_pp_yes = I.field(k, "_yesLabel"); f_pp_desc = I.field(k, "_description"); f_pp_sub = I.field(k, "_subDescription"); }
    if ((k = I.class_from_name(img, "", "UILabel"))) { m_lab_overflow = I.method(k, "set_overflowMethod", 1); m_lab_fsize = I.method(k, "get_fontSize", 0); m_lab_setfsize = I.method(k, "set_fontSize", 1); m_lab_maxlines = I.method(k, "set_maxLineCount", 1); }
    if ((k = I.class_from_name(img, "", "UIWidget"))) { m_w_width = I.method(k, "get_width", 0); m_w_setwidth = I.method(k, "set_width", 1);
          m_w_pivot = I.method(k, "set_pivot", 1); m_w_height = I.method(k, "get_height", 0); m_w_setheight = I.method(k, "set_height", 1); t_widget = type_of(k); }
    { void *trk = ue ? I.class_from_name(ue, "UnityEngine", "Transform") : NULL; if (trk) m_tr_setpos = I.method(trk, "set_position", 1); }
    (void)t_shifter_btn;
    fprintf(stderr, "[subway] menus 2: children %s, bounds %s, labels %s, characters %s, awards %s, settings %s\n",
            m_children ? "yes" : "no", m_coll_bounds ? "yes" : "no", m_label_text ? "yes" : "no",
            f_cs_select && f_cs_shifter ? "yes" : "no", f_aw_collect ? "yes" : "no", f_sp_table ? "yes" : "no");
}

static void *children(void *comp, void *type)
{
    if (!comp || !type || !m_children) return NULL;
    uint8_t no = 0;
    void *exc = NULL, *args[2] = { type, &no };
    void *r = I.invoke(m_children, comp, args, &exc);
    return exc ? NULL : r;
}

// a world box (center, extents) on the screen, through the camera that draws the object's layer
static int project_box(void *go, const float *bb, float *r)
{
    int layer = go ? integer(m_get_layer, go, -1) : -1;
    void *cam = layer >= 0 ? call1(m_find_cam, NULL, &layer) : NULL;
    if (!cam) return 0;
    float lo[3] = { bb[0] - bb[3], bb[1] - bb[4], bb[2] }, hi[3] = { bb[0] + bb[3], bb[1] + bb[4], bb[2] };
    void *p = call1(m_w2s, cam, lo);
    if (!p) return 0;
    float a[3], c[3];
    memcpy(a, I.unbox(p), sizeof a);
    void *q = call1(m_w2s, cam, hi);
    if (!q) return 0;
    memcpy(c, I.unbox(q), sizeof c);
    r[0] = fminf(a[0], c[0]); r[2] = fmaxf(a[0], c[0]);
    r[1] = scr_h - fmaxf(a[1], c[1]); r[3] = scr_h - fminf(a[1], c[1]);
    return r[2] - r[0] >= 2 && r[3] - r[1] >= 2;
}

static int coll_rect(void *col, float *r, float *world_h)
{
    void *b = m_coll_bounds ? call(m_coll_bounds, col) : NULL;
    if (!b) return 0;
    float bb[6];
    memcpy(bb, I.unbox(b), sizeof bb);
    if (world_h) *world_h = bb[4] * 2;
    return project_box(go_of(col), bb, r);
}

static void label_of(void *comp, char *out, int n)
{
    out[0] = 0;
    void *arr = children(comp, t_label);
    if (arr_len(arr)) cstr(call(m_label_text, arr_at(arr, 0)), out, n);
    for (char *p = out; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
}

static void lower(char *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32; }

struct tgt { void *col; float r[4], wh; int sv; char name[32], text[40]; };
static struct tgt T[64];
static int nT, gsel = -1;
static void *SVs[8];
static float SVclip[8][4];
static int nSV;
static void *g_root;
enum { K_GENERIC, K_CHAR, K_AWARDS, K_SETTINGS, K_PRIVACY };
static int g_kind, chr_mode, g_theme = -1;
static double g_t_entry, g_t_scan, g_t_scan2;
static void *g_sel_col;
static int g_pending_dir;
static float aw_r[4];
static int aw_has;
static float chr_sel_r[4], chr_car_r[4];
static int chr_has_car;
static int chr_has_sel;

static void sv_clip(void *sv, float *c)
{
    c[0] = 0; c[1] = 0; c[2] = scr_w; c[3] = scr_h;
    void *panel = call(U.sv_panel, sv);
    void *arr = panel && U.panel_corners ? call(U.panel_corners, panel) : NULL;
    void *go = go_of(panel);
    int layer = go ? integer(m_get_layer, go, -1) : -1;
    void *cam = layer >= 0 ? call1(m_find_cam, NULL, &layer) : NULL;
    if (!arr || !cam || arr_len(arr) != 4) return;
    float *v = (float *)((char *)arr + 16), xs[4], ys[4];
    for (int i = 0; i < 4; i++)
    {
        void *p = call1(m_w2s, cam, v + 3 * i);
        if (!p) return;
        float *q = (float *)I.unbox(p);
        xs[i] = q[0]; ys[i] = scr_h - q[1];
    }
    c[0] = fminf(xs[0], xs[1]); c[2] = fmaxf(xs[2], xs[3]); c[1] = fminf(ys[1], ys[2]); c[3] = fmaxf(ys[0], ys[3]);
}

static int visible(const struct tgt *t)
{
    const float *c = t->sv >= 0 ? SVclip[t->sv] : NULL;
    float x0 = 0, y0 = 0, x1 = scr_w, y1 = scr_h;
    if (c) { x0 = fmaxf(x0, c[0]); y0 = fmaxf(y0, c[1]); x1 = fminf(x1, c[2]); y1 = fminf(y1, c[3]); }
    float cx = (t->r[0] + t->r[2]) / 2, cy = (t->r[1] + t->r[3]) / 2;
    return cx > x0 && cx < x1 && cy > y0 && cy < y1;
}

static int is_close(const struct tgt *t)
{
    return strstr(t->name, "close") || strstr(t->name, "exit") || !strcmp(t->name, "backbutton");
}

static void hide_go(void *go, const char *what)
{
    if (!active(go)) return;
    uint8_t no = 0;
    call1(U.go_setactive, go, &no);
    fprintf(stderr, "[subway] menus: hid %s\n", what);
}

// the settings without Facebook, Kiloo's support and its web address; the privacy note without "Leave"
static int saver_row(void *table);
static int saver_tap(void *col);
static int screen_fixes(void)
{
    int n = 0;
    if (g_kind == K_SETTINGS && f_sp_table)
    {
        void *gos[5] = { ofield(g_root, f_sp_fbin), ofield(g_root, f_sp_fbout), ofield(g_root, f_sp_support),
                         ofield(g_root, f_sp_topRun), ofield(g_root, f_sp_messages) };
        static const char *const names[5] = { "facebook log in", "facebook log out", "support", "top run challengers", "messages" };
        for (int i = 0; i < 5; i++) if (active(gos[i])) { hide_go(gos[i], names[i]); n++; }
        void *ci = ofield(g_root, f_sp_contact);                // a Transform
        if (ci && active(go_of(ci))) { hide_go(go_of(ci), "contact info"); n++; }
        void *table = ofield(g_root, f_sp_table);
        n += saver_row(table);
        if (n && table) call(U.table_repos, table);
    }
    if (g_kind == K_PRIVACY && f_pp_yes)
    {
        // the note: one label, many lines in a small font, growing down; the window and its button follow
        void *desc = ofield(g_root, f_pp_desc);
        float x0, y0, x1, y1;
        if (pp_fixed == 0 && desc && widget_rect(desc, &x0, &y0, &x1, &y1))
        {
            int w = integer(m_w_width, desc, 0), fs = integer(m_lab_fsize, desc, 0);
            if (w > 0 && x1 - x0 > 10) { int nw = (int)(w * 580.f / (x1 - x0)); call1(m_w_setwidth, desc, &nw); }
            int top = 1;                                       // UIWidget.Pivot.Top: the text grows downwards
            call1(m_w_pivot, desc, &top);
            int nfs = fs > 0 ? (int)(fs * 0.8f + 0.5f) : 16;
            if (nfs < 12) nfs = 12;
            pp_est = y0 + 3 * (y1 - y0) * (fs > 0 ? (float)nfs / fs : 0.8f) * 1.08f;   // 9 lines
            call1(m_lab_setfsize, desc, &nfs);
            int resize = 3, nolimit = 0;                       // ResizeHeight, any number of lines
            call1(m_lab_maxlines, desc, &nolimit);
            call1(m_lab_overflow, desc, &resize);
            pp_fs = nfs;
            if (f_rect_upd && I.field_set) { int zero = 0; I.field_set(desc, f_rect_upd, &zero); }   // anchors: only when enabled
            fprintf(stderr, "[subway] privacy note: %.0f,%.0f-%.0f,%.0f width %d font %d -> %d\n", x0, y0, x1, y1, w, fs, nfs);
            pp_fixed = 1;
        }
        else if (0 && pp_fixed == 1 && desc && widget_rect(desc, &x0, &y0, &x1, &y1))
        {   // the note's bottom now: the Close button below it, the window as tall as needed
            pp_fixed = 2;
            void *stay = NULL, *bg = NULL;
            for (int i = 0; i < nT; i++)
            {
                if (!strcmp(T[i].name, "staybutton")) stay = T[i].col;
            }
            void *cols = children(call(U.comp_tr, g_root), t_collider);
            for (int i = 0; i < arr_len(cols); i++)
            {
                char nm[32];
                name_of(go_of(arr_at(cols, i)), nm, sizeof nm);
                lower(nm);
                if (strstr(nm, "bgfill")) bg = arr_at(cols, i);
                if (!stay && strstr(nm, "staybutton")) stay = arr_at(cols, i);
            }
            float sr[4];
            void *b = call1(U.abs_bounds, NULL, call(U.comp_tr, desc));
            if (stay && b && coll_rect(stay, sr, NULL) && y1 - y0 > 2)
            {
                float wpp = ((float *)I.unbox(b))[4] * 2 / (y1 - y0);          // world units a screen pixel
                float dy = fmaxf(y1, pp_est) + 10 - sr[1];
                fprintf(stderr, "[subway] privacy note now %.0f,%.0f-%.0f,%.0f, Close at %.0f,%.0f: %.0f px down\n", x0, y0, x1, y1, sr[0], sr[1], dy);
                if (dy > 0 && U.tr_pos && m_tr_setpos)
                {
                    void *str = call(U.comp_tr, stay);
                    void *p = call(U.tr_pos, str);
                    if (p) { float v[3]; memcpy(v, I.unbox(p), sizeof v); v[1] -= dy * wpp; call1(m_tr_setpos, str, v); }
                    // the window: as much taller, grown downwards (its widgets in the bgfill object)
                    void *ws = bg ? children(call(U.comp_tr, bg), t_widget) : NULL;
                    for (int i = 0; i < arr_len(ws); i++)
                    {
                        void *wd = arr_at(ws, i);
                        float a0, b0, a1, b1;
                        int h = integer(m_w_height, wd, 0);
                        if (h <= 0 || !widget_rect(wd, &a0, &b0, &a1, &b1) || b1 - b0 < 50) continue;
                        int nh = h + (int)(dy * h / (b1 - b0)) + 1;
                        call1(m_w_setheight, wd, &nh);
                        void *wt = call(U.comp_tr, wd);
                        void *q = call(U.tr_pos, wt);
                        if (q) { float v[3]; memcpy(v, I.unbox(q), sizeof v); v[1] -= dy * wpp / 2; call1(m_tr_setpos, wt, v); }
                    }
                }
            }
        }
        // only the "Leave" button itself (its label's parent was the whole window)
        void *cols = children(call(U.comp_tr, g_root), t_collider);
        for (int i = 0; i < arr_len(cols); i++)
        {
            void *go = go_of(arr_at(cols, i));
            char nm[32];
            name_of(go, nm, sizeof nm);
            lower(nm);
            if ((strstr(nm, "leave") || strstr(nm, "yes")) && active(go)) { hide_go(go, nm); n++; }
        }
    }
    return n;
}

static void nav_scan(void)
{
    g_t_scan = now();
    nT = 0; nSV = 0;
    if (!g_root) return;
    void *rtr = call(U.comp_tr, g_root);
    if (screen_fixes()) { }
    void *svs = children(rtr, t_scrollview);
    for (int i = 0; i < arr_len(svs) && nSV < 8; i++) { SVs[nSV] = arr_at(svs, i); sv_clip(SVs[nSV], SVclip[nSV]); nSV++; }
    void *svtr[8];
    for (int i = 0; i < nSV; i++) svtr[i] = call(U.comp_tr, SVs[i]);
    void *cols = children(rtr, t_collider);
    for (int i = 0; i < arr_len(cols) && nT < 64; i++)
    {
        void *c = arr_at(cols, i);
        if (U.coll_enabled && !truth(U.coll_enabled, c)) continue;
        struct tgt *t = &T[nT];
        if (!coll_rect(c, t->r, &t->wh)) continue;
        if (t->r[2] < -200 || t->r[0] > scr_w + 200 || t->r[3] < -2000 || t->r[1] > scr_h + 2000) continue;
        t->col = c;
        name_of(go_of(c), t->name, sizeof t->name);
        lower(t->name);
        {
            static const char *const skip[] = { "background", "bgfill", "scrollcollider", "clickcatcher", "version",
                                                 "coinbox", "charactercollider", "boardcollider", "catcher", NULL };
            int bad = (t->r[2] - t->r[0]) * (t->r[3] - t->r[1]) > 0.35f * scr_w * scr_h;
            for (int k = 0; !bad && skip[k]; k++) bad = strstr(t->name, skip[k]) != NULL;
            if (!strcmp(t->name, "charactercollider") || !strcmp(t->name, "boardcollider")) { memcpy(chr_car_r, t->r, sizeof chr_car_r); chr_has_car = 1; }
            if (bad) continue;
        }
        label_of(c, t->text, sizeof t->text);
        t->sv = -1;
        void *p = call(U.comp_tr, c);
        for (int d = 0; d < 14 && p && t->sv < 0; d++)
        {
            for (int s = 0; s < nSV; s++) if (p == svtr[s]) t->sv = s;
            p = call(U.tr_parent, p);
        }
        nT++;
    }
    // the selection again: the same collider, else the nearest to where it was
    int found = -1;
    for (int i = 0; i < nT; i++) if (T[i].col == g_sel_col) found = i;
    gsel = found;
    static int dumped[32];
    unsigned hsh = 0;
    for (const char *p = g_navname; *p; p++) hsh = hsh * 31 + *p;
    if (!dumped[hsh % 32])
    {
        dumped[hsh % 32] = 1;
        fprintf(stderr, "[subway] menus: '%s' has %d buttons, %d lists:\n", g_navname, nT, nSV);
        for (int i = 0; i < nT; i++)
            fprintf(stderr, "[subway]   %-24s '%s' %.0f,%.0f-%.0f,%.0f list %d\n", T[i].name, T[i].text, T[i].r[0], T[i].r[1], T[i].r[2], T[i].r[3], T[i].sv);
    }
}

static void tap_at(const float *r, const char *what);
static void nav_select(int i, const char *why)
{
    gsel = i;
    g_sel_col = i >= 0 ? T[i].col : NULL;
    if (i >= 0) fprintf(stderr, "[subway] menus: %s -> %s '%s'\n", why, T[i].name, T[i].text);
}

static void nav_default(void)
{
    int best = -1;
    float bs = 1e9f;
    for (int i = 0; i < nT; i++)
    {
        if (!visible(&T[i]) || is_close(&T[i])) continue;
        if (g_kind == K_PRIVACY) { char lt[40]; snprintf(lt, sizeof lt, "%s", T[i].text); lower(lt); if (strstr(lt, "close")) { best = i; break; } }
        if (g_kind == K_CHAR && T[i].r[1] < scr_h * 0.7f) continue;     // the tabs at the bottom
        float s = T[i].r[1] * 4 + T[i].r[0];
        if (g_kind == K_CHAR) s = fabsf((T[i].r[0] + T[i].r[2]) / 2 - scr_w / 2.f);
        if (s < bs) { bs = s; best = i; }
    }
    nav_select(best, "first");
}

// screen pixels down the list (negative: up), through the scroll view
static void sv_scroll(int s, float dy, float wh_per_px)
{
    if (s < 0 || s >= nSV || !U.sv_move) return;
    void *sc = call(U.tr_scale, call(U.comp_tr, SVs[s]));
    float ls = sc ? ((float *)I.unbox(sc))[1] : 0;
    if (ls == 0 || wh_per_px <= 0) return;
    float v[3] = { 0, dy * wh_per_px / ls, 0 };
    call1(U.sv_move, SVs[s], v);
    uint8_t no = 0;
    call1(U.sv_restrict, SVs[s], &no);
}

static void nav_into_view(int i)
{
    struct tgt *t = &T[i];
    if (t->sv < 0) return;
    const float *c = SVclip[t->sv];
    float dy = 0, m = 8;
    if (t->r[3] > c[3] - m) dy = t->r[3] - (c[3] - m);
    if (t->r[1] < c[1] + m) dy = t->r[1] - (c[1] + m);
    float sh = t->r[3] - t->r[1];
    if (fabsf(dy) >= 1 && sh > 1) { sv_scroll(t->sv, dy, t->wh / sh); g_t_scan2 = now() + 0.15; }
}

static void nav_move(int dir)
{
    if (gsel < 0) { nav_default(); return; }
    struct tgt *a = &T[gsel];
    float ax = (a->r[0] + a->r[2]) / 2, ay = (a->r[1] + a->r[3]) / 2;
    int best = -1;
    float bs = 1e9f;
    for (int i = 0; i < nT; i++)
    {
        if (i == gsel) continue;
        struct tgt *b = &T[i];
        if ((g_kind == K_CHAR || g_kind == K_AWARDS) && chr_mode == 1 && b->r[1] < scr_h * 0.8f) continue;
        float dx = (b->r[0] + b->r[2]) / 2 - ax, dy = (b->r[1] + b->r[3]) / 2 - ay, s;
        if (dir == 1 && dy < -6) s = -dy + 3 * fabsf(dx);
        else if (dir == 2 && dy > 6) s = dy + 3 * fabsf(dx);
        else if (dir == 3 && dx < -6) s = -dx + 3 * fabsf(dy);
        else if (dir == 4 && dx > 6) s = dx + 3 * fabsf(dy);
        else continue;
        if (!visible(b) && (b->sv < 0 || b->sv != a->sv)) continue;      // hidden, and not in our list
        if (s < bs) { bs = s; best = i; }
    }
    if (best >= 0) { nav_select(best, "move"); nav_into_view(best); return; }
    // the end of what is listed: scroll the list a page and look again
    if ((dir == 1 || dir == 2) && a->sv >= 0)
    {
        const float *c = SVclip[a->sv];
        float sh = a->r[3] - a->r[1];
        if (sh > 1) { sv_scroll(a->sv, (dir == 2 ? 0.5f : -0.5f) * (c[3] - c[1]), a->wh / sh); g_pending_dir = dir; g_t_scan2 = now() + 0.15; }
    }
}

static void tap_at(const float *r, const char *what)
{
    float x = (r[0] + r[2]) / 2, y = (r[1] + r[3]) / 2;
    fprintf(stderr, "[subway] menus: tap %s at %.0f,%.0f\n", what, x, y);
    pointer_tap(x / scr_w, y / scr_h);
}

// characters: the select/buy button, the outfits (theme buttons) left to right
static void chr_measure(void)
{
    void *sel = ofield(g_root, g_f_select);
    chr_has_sel = sel && active(go_of(sel)) && tr_rect(call(U.comp_tr, sel), chr_sel_r);
}

static int chr_themes(float rs[][4], int max)
{
    void *sh = ofield(g_root, g_f_shifter);
    if (!sh || !active(go_of(sh))) return 0;
    void *cols = children(call(U.comp_tr, sh), t_collider);
    int n = 0;
    for (int i = 0; i < arr_len(cols) && n < max; i++)
    {
        void *c = arr_at(cols, i);
        if (U.coll_enabled && !truth(U.coll_enabled, c)) continue;
        if (coll_rect(c, rs[n], NULL)) n++;
    }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && rs[j][0] < rs[j - 1][0]; j--)
        { float t[4]; memcpy(t, rs[j], sizeof t); memcpy(rs[j], rs[j - 1], sizeof t); memcpy(rs[j - 1], t, sizeof t); }
    return n;
}

// awards: the top award that can be collected
static void aw_measure(void)
{
    aw_has = 0;
    void *cells = children(call(U.comp_tr, g_root), t_awardcell);
    float best = 1e9f;
    for (int i = 0; i < arr_len(cells); i++)
    {
        void *go = ofield(arr_at(cells, i), f_aw_collect);      // a GameObject
        float r[4];
        if (!active(go) || !tr_rect(call(U.go_tr, go), r)) continue;
        if (r[3] < 30 || r[1] > scr_h - 10) continue;            // out of the list's view
        if (r[1] < best) { best = r[1]; memcpy(aw_r, r, sizeof r); aw_has = 1; }
    }
}

static void nav_draw_set(void)
{
    int nf = 0, ni = 0;
    if (g_kind == K_CHAR && chr_mode == 0)
    {
        if (chr_has_sel)
        {
            frames[nf++] = (struct frame){ (short)chr_sel_r[0], (short)chr_sel_r[1], (short)chr_sel_r[2], (short)chr_sel_r[3], 0 };
            icons[ni++] = (struct icon){ (short)(chr_sel_r[2] - 12), (short)(chr_sel_r[3] - 12), 'A' };
        }
    }
    else if (g_kind == K_AWARDS && chr_mode == 0)
    {
        if (aw_has) icons[ni++] = (struct icon){ (short)(aw_r[2] + 14), (short)((aw_r[1] + aw_r[3]) / 2), 'A' };
    }
    else if (gsel >= 0 && gsel < nT)
    {
        struct tgt *t = &T[gsel];
        float k[4] = { t->r[0], t->r[1], t->r[2], t->r[3] };
        if (t->sv >= 0) { const float *c = SVclip[t->sv]; k[0] = fmaxf(k[0], c[0]); k[1] = fmaxf(k[1], c[1]); k[2] = fminf(k[2], c[2]); k[3] = fminf(k[3], c[3]); }
        if (k[2] > k[0] && k[3] > k[1])
        {
            frames[nf++] = (struct frame){ (short)k[0], (short)k[1], (short)k[2], (short)k[3], 0 };
            icons[ni++] = (struct icon){ (short)(k[2] - 12), (short)(k[3] - 12), 'A' };
        }
    }
    for (int i = 0; i < nT && ni < 8; i++)
        if (is_close(&T[i]) && visible(&T[i]))
        { icons[ni++] = (struct icon){ (short)(T[i].r[0] - 14), (short)((T[i].r[1] + T[i].r[3]) / 2), 'B' }; break; }
    n_frames = nf;
    n_icons = ni;
}

static void nav_refresh(void)
{
    nav_scan();
    if (g_kind == K_CHAR) chr_measure();
    if (g_kind == K_AWARDS) aw_measure();
    if (g_pending_dir) { int d = g_pending_dir; g_pending_dir = 0; nav_move(d); }
    if (gsel < 0 && !((g_kind == K_CHAR || g_kind == K_AWARDS) && chr_mode == 0)) nav_default();
    nav_draw_set();
}

// every frame in a navigated menu: only clocks, unless it just opened or a button was pressed
static void nav_tick(int fresh, const char *name)
{
    double t = now();
    if (!fresh && g_kind == K_PRIVACY && pp_fixed) privacy_keep();
    if (fresh)
    {
        snprintf(g_navname, sizeof g_navname, "%s", name);
        g_root = cached_screen(name);
        int board = strstr(name, "Board") != NULL;
        g_f_select = board ? f_bs_select : f_cs_select; g_f_shifter = board ? f_bs_shifter : f_cs_shifter;
        g_kind = strstr(name, "Character") || board ? K_CHAR : strstr(name, "Award") ? K_AWARDS : strstr(name, "Settings") ? K_SETTINGS
               : strstr(name, "Privacy") ? K_PRIVACY : K_GENERIC;
        pp_fixed = 0; pp_resets = 0;
        nT = 0; gsel = -1; g_sel_col = NULL; chr_mode = 0; g_theme = -1; g_pending_dir = 0; aw_has = 0; chr_has_sel = 0;
        n_frames = 0; n_icons = 0;
        g_t_entry = t; g_t_scan = 0; g_t_scan2 = t + 0.35;
        fprintf(stderr, "[subway] menus: '%s'%s\n", name, g_root ? "" : " (no screen object)");
        return;
    }
    if (!g_root) return;
    if (g_t_scan2 && t >= g_t_scan2) { g_t_scan2 = 0; nav_refresh(); }
    else if (t - g_t_entry < 1.5 && t - g_t_scan > 0.5) nav_refresh();     // the screen settles as it opens
}

static void nav_close(void)
{
    if (!nT) nav_scan();
    for (int i = 0; i < nT; i++)
        if (is_close(&T[i]) && visible(&T[i])) { tap_at(T[i].r, T[i].name); g_t_scan2 = now() + 0.4; return; }
    void *ui = ui_instance();
    if (!ui) return;
    if (g_popup[0] && m_ui_close)
    {
        void *exc = NULL, *args[1] = { mstr(g_popup) };
        I.invoke(m_ui_close, ui, args, &exc);
        fprintf(stderr, "[subway] B: closed %s\n", g_popup);
    }
    else if (m_ui_back) { call(m_ui_back, ui); fprintf(stderr, "[subway] B: back from %s\n", g_navname); }
}

static void nav_action(int a)
{
    if (!g_root) return;
    double t = now();
    if (a == ACT_GN_B) { nav_close(); return; }
    if (g_kind == K_CHAR && chr_mode == 0)
    {
        if (a == ACT_LEFT || a == ACT_RIGHT)
        {   // the next character: the carousel swiped the other way
            float cx = chr_has_car ? (chr_car_r[0] + chr_car_r[2]) / 2 : scr_w / 2.f;
            float cy = chr_has_car ? (chr_car_r[1] + chr_car_r[3]) / 2 : scr_h * 0.72f;
            float step = 80.f * scr_w / 640;
            pointer_tap((cx + (a == ACT_RIGHT ? step : -step)) / scr_w, cy / scr_h);
            fprintf(stderr, "[subway] menus: character %s\n", a == ACT_RIGHT ? "next" : "previous");
            g_theme = -1;
        }
        else if (a == ACT_DOWN) { chr_mode = 1; gsel = -1; nav_default(); }
        else if (a == ACT_GN_A) { chr_measure(); if (chr_has_sel) tap_at(chr_sel_r, "select/buy"); }
        else if (a == ACT_GN_L || a == ACT_GN_R)
        {
            float rs[8][4];
            int n = chr_themes(rs, 8);
            if (n > 1)
            {
                if (g_theme < 0 || g_theme >= n) g_theme = 0;
                g_theme = a == ACT_GN_R ? (g_theme + 1) % n : (g_theme + n - 1) % n;
                tap_at(rs[g_theme], "outfit");
            }
            else fprintf(stderr, "[subway] menus: %d outfit(s) here\n", n);
        }
        g_t_scan2 = t + 0.4;
        return;
    }
    if (g_kind == K_CHAR && chr_mode == 1 && a == ACT_UP) { chr_mode = 0; gsel = -1; g_sel_col = NULL; nav_draw_set(); return; }
    if (g_kind == K_AWARDS && chr_mode == 0 && (a == ACT_LEFT || a == ACT_RIGHT))
    {   // to the tabs
        chr_mode = 1; gsel = -1;
        if (!nT) nav_scan();
        int best = -1; float bs = 1e9f;
        for (int i = 0; i < nT; i++)
            if (T[i].r[1] > scr_h * 0.8f && T[i].sv < 0)
            { float s = fabsf((T[i].r[0] + T[i].r[2]) / 2 - scr_w / 2.f); if (s < bs) { bs = s; best = i; } }
        nav_select(best, "tabs");
        nav_draw_set();
        return;
    }
    if (g_kind == K_AWARDS && chr_mode == 1 && a == ACT_UP) { chr_mode = 0; gsel = -1; g_sel_col = NULL; nav_draw_set(); return; }
    if (g_kind == K_AWARDS && chr_mode == 0)
    {
        if (a == ACT_GN_A) { aw_measure(); if (aw_has) tap_at(aw_r, "collect"); }
        else if ((a == ACT_UP || a == ACT_DOWN) && nSV)
        {   // the list moves a third of its height
            const float *c = SVclip[0];
            float h = c[3] - c[1];
            for (int i = 0; i < nT; i++)
                if (T[i].sv == 0 && T[i].r[3] - T[i].r[1] > 1) { sv_scroll(0, (a == ACT_DOWN ? 0.33f : -0.33f) * h, T[i].wh / (T[i].r[3] - T[i].r[1])); break; }
        }
        g_t_scan2 = t + 0.35;
        return;
    }
    if (a >= ACT_UP && a <= ACT_RIGHT)
    {
        int dir = a == ACT_UP ? 1 : a == ACT_DOWN ? 2 : a == ACT_LEFT ? 3 : 4;
        if (!nT) nav_scan();
        nav_move(dir);
        nav_draw_set();
        return;
    }
    if (a == ACT_GN_A && gsel >= 0 && gsel < nT)
    {
        float r[4];
        void *c = T[gsel].col;
        if (saver_tap(c)) return;
        if (!coll_rect(c, r, NULL)) memcpy(r, T[gsel].r, sizeof r);
        tap_at(r, T[gsel].name);
        g_t_scan2 = t + 0.4;
    }
}

// B: the game had Android's back key; if the screen is still there a moment later, close it here
static void nav_back_check(int mode, const char *name)
{
    if (!g_back_t || now() - g_back_t < 0.7) return;
    g_back_t = 0;
    if (mode != M_NAV || strcmp(name, g_back_name)) return;
    void *ui = ui_instance();
    if (!ui) return;
    if (g_popup[0] && m_ui_close)
    {
        void *exc = NULL, *args[1] = { mstr(g_popup) };
        I.invoke(m_ui_close, ui, args, &exc);
        fprintf(stderr, "[subway] B: closed %s\n", g_popup);
    }
    else if (m_ui_back) { call(m_ui_back, ui); fprintf(stderr, "[subway] B: back from %s\n", name); }
}

// game over: the "Log in to compete with friends" button away (a look at its buttons as it opens)
static void gameover_fixes(void)
{
    void *scr = cached_screen("GameoverUI");
    void *cols = scr ? children(call(U.comp_tr, scr), t_collider) : NULL;
    for (int i = 0; i < arr_len(cols); i++)
    {
        void *c = arr_at(cols, i);
        char txt[48];
        label_of(c, txt, sizeof txt);
        lower(txt);
        if (strstr(txt, "log in") || strstr(txt, "facebook") || strstr(txt, "compete"))
        {
            void *go = go_of(c);
            hide_go(go, "game over facebook log in");
        }
    }
}

// boosts: the mystery box's "View Prizes", left of its Buy on the same row
static int prize_rect(void *item, const float *buy, float *out)
{
    void *cols = children(call(U.comp_tr, item), t_collider);
    float bcy = (buy[1] + buy[3]) / 2;
    for (int i = 0; i < arr_len(cols); i++)
    {
        float r[4];
        void *c = arr_at(cols, i);
        if (!coll_rect(c, r, NULL)) continue;
        float cy = (r[1] + r[3]) / 2;
        if (r[2] <= buy[0] + 2 && fabsf(cy - bcy) < 16 && r[3] - r[1] < 60) { memcpy(out, r, sizeof r); return 1; }
    }
    return 0;
}

int subway_remap(int keycode)
{
    return keycode;
}

/* ---- build 14: the pause screen and the run's two boosts on the pad --------------------------------- */
// pause: A resumes, B goes home, SELECT opens the settings; where its three buttons are, twice a second
static int button_for_label(void *root, void *label, float *out);
static void pause_tick(int fresh)
{
    static double tp;
    double t = now();
    if (!fresh && t - tp < 0.5) return;
    tp = t;
    void *scr = cached_screen("PauseUI");
    int ni = 0;
    static const char ic[3] = { 'A', 'B', 's' };
    for (int i = 0; i < 3; i++)
    {
        float x0, y0, x1, y1;
        void *lab = scr ? ofield(scr, f_pz[i]) : NULL;
        pz_has[i] = lab && active(go_of(lab)) && widget_rect(lab, &x0, &y0, &x1, &y1) && x1 - x0 > 4;
        if (!pz_has[i]) continue;
        float b[4];
        if (!button_for_label(scr, lab, b)) { b[0] = x0; b[1] = y0; b[2] = x1; b[3] = y1; }
        memcpy(pz_r[i], b, sizeof b);
        icons[ni++] = ic[i] == 's' ? (struct icon){ (short)((b[0] + b[2]) / 2), (short)(b[3] + 9), 's' }
                                   : (struct icon){ (short)(b[2] - 6), (short)(b[3] - 6), ic[i] };
    }
    n_icons = ni;
    if (fresh) fprintf(stderr, "[subway] pause: resume %d (%.0f,%.0f-%.0f,%.0f) home %d (%.0f,%.0f-%.0f,%.0f) settings %d (%.0f,%.0f-%.0f,%.0f)\n",
        pz_has[0], pz_r[0][0], pz_r[0][1], pz_r[0][2], pz_r[0][3], pz_has[1], pz_r[1][0], pz_r[1][1], pz_r[1][2], pz_r[1][3],
        pz_has[2], pz_r[2][0], pz_r[2][1], pz_r[2][2], pz_r[2][3]);
}

// the run: the score booster (blue, Y) and the headstart (yellow, B) while their buttons are out
static void run_tick(int fresh)
{
    static double tr;
    double t = now();
    if (fresh) { pw_on[0] = pw_on[1] = 0; n_icons = 0; }
    if (!fresh && t - tr < 0.25) return;
    tr = t;
    void *h = m_sp_inst ? call(m_sp_inst, NULL) : NULL;
    int ni = 0;
    static const char ic[2] = { 'Y', 'B' };
    for (int i = 0; i < 2; i++)
    {
        pw_on[i] = h && m_sp_act[i] && truth(m_sp_act[i], h);
        if (!pw_on[i]) continue;
        void *btn = ofield(h, f_sp_btn[i]);
        void *cs = btn ? children(btn, t_collider) : NULL;
        float r[4];
        if (arr_len(cs) && coll_rect(arr_at(cs, 0), r, NULL) && r[2] > 0 && r[0] < scr_w)
            icons[ni++] = (struct icon){ (short)(r[0] + 10), (short)(r[3] - 10), ic[i] };
    }
    n_icons = ni;
}

static void pw_use(int n)
{
    void *h = m_sp_inst ? call(m_sp_inst, NULL) : NULL;
    if (!h || !m_sp_click) return;
    void *exc = NULL, *args[1] = { &n };
    I.invoke(m_sp_click, h, args, &exc);
    fprintf(stderr, "[subway] %s%s\n", n == 1 ? "Y: score booster" : "B: headstart", exc ? " (threw)" : "");
}

/* ---- build 15: the front's icons ride with the menu's own slide-in --------------------------------- */
// an object's place on the screen, through the camera that draws its layer
static int obj_px(void *comp, float *p)
{
    void *go = go_of(comp);
    int layer = go ? integer(m_get_layer, go, -1) : -1;
    void *cam = layer >= 0 ? call1(m_find_cam, NULL, &layer) : NULL;
    void *w = cam ? call(U.tr_pos, call(U.comp_tr, comp)) : NULL;
    if (!w) return 0;
    float v[3];
    memcpy(v, I.unbox(w), sizeof v);
    void *q = call1(m_w2s, cam, v);
    if (!q) return 0;
    float *o = (float *)I.unbox(q);
    p[0] = o[0]; p[1] = scr_h - o[1];
    return 1;
}

// the front screen's buttons, where they really are (any screen size): Play, Me, Shop, Settings
static void front_icons(int fresh)
{
    static double t0, tl;
    double t = now();
    if (fresh) t0 = t;
    if (!fresh && t - tl < (t - t0 < 2.0 ? 0.1 : 0.5)) return;     // often while the menu slides in
    tl = t;
    void *scr = cached_screen("FrontUI");
    if (!scr) return;
    void *c = f_fs_start ? ofield(scr, f_fs_start) : NULL;            // a Collider
    float r[4];
    ft_has[0] = c && coll_rect(c, r, NULL); if (ft_has[0]) memcpy(ft_r[0], r, sizeof r);
    void *me = f_fs_me ? ofield(scr, f_fs_me) : NULL;
    ft_has[1] = me && button_for_label(scr, me, r); if (ft_has[1]) memcpy(ft_r[1], r, sizeof r);
    void *sh = f_fs_shop ? ofield(scr, f_fs_shop) : NULL;
    ft_has[2] = sh && rect_of_comp(sh, r); if (ft_has[2]) memcpy(ft_r[2], r, sizeof r);
    void *st = f_fs_settings ? ofield(scr, f_fs_settings) : NULL;
    ft_has[3] = st && rect_of_comp(st, r); if (ft_has[3]) memcpy(ft_r[3], r, sizeof r);
    int ni = 0;
    float k = scr_h / 480.f;
    if (ft_has[1]) icons[ni++] = (struct icon){ (short)(ft_r[1][2] - 8 * k), (short)(ft_r[1][3] - 12 * k), 'Y' };
    else icons[ni++] = (struct icon){ (short)(372 * scr_w / 640), (short)(462 * k), 'Y' };
    if (ft_has[3]) icons[ni++] = (struct icon){ (short)((ft_r[3][0] + ft_r[3][2]) / 2), (short)(ft_r[3][3] + 9), 's' };
    else icons[ni++] = (struct icon){ (short)(611 * scr_w / 640), (short)(54 * k), 's' };
    if (ft_has[2]) icons[ni++] = (struct icon){ (short)(ft_r[2][0] + 10 * k), (short)(ft_r[2][3] - 12 * k), 'X' };
    else icons[ni++] = (struct icon){ (short)(536 * scr_w / 640), (short)(466 * k), 'X' };
    n_icons = ni;
    if (fresh) fprintf(stderr, "[subway] front: play %d me %d shop %d settings %d\n", ft_has[0], ft_has[1], ft_has[2], ft_has[3]);
}

/* ---- build 17 -------------------------------------------------------------------------------------- */
// the privacy note: its font, overflow and line limit back to ours whenever the game resets them
static void privacy_keep(void)
{
    void *desc = ofield(g_root, f_pp_desc);
    if (!desc || pp_fs <= 0) return;
    int fs = integer(m_lab_fsize, desc, 0), ov = m_lab_getov ? integer(m_lab_getov, desc, 3) : 3;
    if (fs == pp_fs && ov == 3) return;
    int resize = 3, nolimit = 0, want = pp_fs;
    call1(m_lab_maxlines, desc, &nolimit);
    call1(m_lab_overflow, desc, &resize);
    call1(m_lab_setfsize, desc, &want);
    if (pp_resets++ < 5) fprintf(stderr, "[subway] privacy note reset by the game (font %d, overflow %d): set again\n", fs, ov);
}

// the tutorial's hints, for a pad: each hint object of the tutorial track gets a console text
static void tutorial_texts(void)
{
    void *all = t_tut && f_tut_text ? find_all(t_tut) : NULL;
    int n = arr_len(all), done = 0;
    for (int i = 0; i < n; i++)
    {
        void *te = arr_at(all, i);
        char tx[128], lo[128];
        cstr(ofield(te, f_tut_text), tx, sizeof tx);
        if (!tx[0] || !strncmp(tx, "Press", 5) || !strncmp(tx, "Use ", 4)) continue;
        snprintf(lo, sizeof lo, "%s", tx);
        lower(lo);
        const char *nt =
            strstr(lo, "hoverboard") || strstr(lo, "twice") || strstr(lo, "double") || strstr(lo, "board") ? "Press (A) to use the hoverboard" :
            strstr(lo, "jump") || strstr(lo, " up") || strstr(lo, "up ") ? "Press UP (d-pad or left stick) to jump" :
            strstr(lo, "roll") || strstr(lo, "down") ? "Press DOWN (d-pad or left stick) to roll" :
            strstr(lo, "left") && strstr(lo, "right") ? "Use LEFT/RIGHT (d-pad or left stick) to change lanes" :
            strstr(lo, "left") ? "Press LEFT (d-pad or left stick) to move left" :
            strstr(lo, "right") ? "Press RIGHT (d-pad or left stick) to move right" : NULL;
        fprintf(stderr, "[subway] tutorial hint '%s'%s%s\n", tx, nt ? " -> " : " (kept)", nt ? nt : "");
        if (!nt || !I.field_set) continue;
        I.field_set(te, f_tut_text, mstr(nt));
        done++;
    }
    if (n) fprintf(stderr, "[subway] tutorial: %d hints, %d for the pad\n", n, done);
}

/* ---- build 19: buttons where they really are; the battery saver in the settings ------------------- */
static void *t_musicbtn, *t_privbtn, *t_sprite, *t_localize, *f_mb_label, *f_mb_off, *m_inst, *m_setparent, *m_sibling,
            *m_getsibling, *m_destroy, *m_setname, *m_label_settext, *m_beh_enable, *m_sp_name, *m_sp_setname, *m_sp_atlas,
            *m_atlas_list, *f_sd_name, *f_tbl_sorting, *f_go_lab[3], *f_sm_lab;
static int saver_on, fps_base;
static void *saver_col_go;

static void resolve_b19(void *img, void *ue)
{
    void *k;
    if ((k = I.class_from_name(img, "", "MusicButton"))) { t_musicbtn = type_of(k); f_mb_label = I.field(k, "musicLabel"); f_mb_off = I.field(k, "iconOff"); }
    if ((k = I.class_from_name(img, "", "PrivacyPolicyButton"))) t_privbtn = type_of(k);
    if ((k = I.class_from_name(img, "", "UILocalize"))) t_localize = type_of(k);
    if ((k = I.class_from_name(img, "", "UISprite"))) { t_sprite = type_of(k); m_sp_name = I.method(k, "get_spriteName", 0); m_sp_setname = I.method(k, "set_spriteName", 1); m_sp_atlas = I.method(k, "get_atlas", 0); }
    if ((k = I.class_from_name(img, "", "UIAtlas"))) m_atlas_list = I.method(k, "get_spriteList", 0);
    if ((k = I.class_from_name(img, "", "UISpriteData"))) f_sd_name = I.field(k, "name");
    if ((k = I.class_from_name(img, "", "UILabel"))) m_label_settext = I.method(k, "set_text", 1);
    if ((k = I.class_from_name(img, "", "UITable"))) f_tbl_sorting = I.field(k, "sorting");
    if ((k = I.class_from_name(img, "", "FrontScreen")))
    { f_fs_start = I.field(k, "startButtonCollider"); f_fs_me = I.field(k, "meTopLabel"); f_fs_shop = I.field(k, "_guidelineButtonShop"); f_fs_settings = I.field(k, "settingsGo"); }
    if ((k = I.class_from_name(img, "", "GameOverScreen")))
    { f_go_lab[0] = I.field(k, "playButtonLabel"); f_go_lab[1] = I.field(k, "homeButtonLabel"); f_go_lab[2] = I.field(k, "boostsButtonLabel"); }
    if ((k = I.class_from_name(img, "", "SaveMePopup"))) f_sm_lab = I.field(k, "saveMeButtonLabel");
    if ((k = I.class_from_name(img, "", "IngameScreen"))) f_ig_pause = I.field(k, "pauseButton");
    void *ob = ue ? I.class_from_name(ue, "UnityEngine", "Object") : NULL;
    void *tr = ue ? I.class_from_name(ue, "UnityEngine", "Transform") : NULL;
    void *be = ue ? I.class_from_name(ue, "UnityEngine", "Behaviour") : NULL;
    m_inst = method_sig(ob, "UnityEngine.Object:Instantiate(UnityEngine.Object)");
    m_destroy = method_sig(ob, "UnityEngine.Object:Destroy(UnityEngine.Object)");
    if (ob) m_setname = I.method(ob, "set_name", 1);
    m_setparent = method_sig(tr, "UnityEngine.Transform:SetParent(UnityEngine.Transform,bool)");
    if (tr) { m_sibling = I.method(tr, "SetSiblingIndex", 1); m_getsibling = I.method(tr, "GetSiblingIndex", 0); }
    if (be) m_beh_enable = I.method(be, "set_enabled", 1);
    fprintf(stderr, "[subway] build 19: instantiate %s, setparent %s, music row %s, front %s\n", m_inst ? "yes" : "no",
            m_setparent ? "yes" : "no", t_musicbtn && f_mb_label ? "yes" : "no", f_fs_start && f_fs_me ? "yes" : "no");
    saver_init();
}

// a component's place: its own collider (or one under it), else its widgets
static int rect_of_comp(void *comp, float *r)
{
    if (!comp) return 0;
    void *cs = children(comp, t_collider);
    if (arr_len(cs) && coll_rect(arr_at(cs, 0), r, NULL)) return 1;
    return tr_rect(call(U.comp_tr, comp), r);
}

// the button a label belongs to: the collider under the label's middle, else the one just above it
static int button_for_label(void *root, void *label, float *out)
{
    float x0, y0, x1, y1;
    if (!root || !label || !widget_rect(label, &x0, &y0, &x1, &y1)) return 0;
    float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, k = scr_h / 480.f;
    void *cs = children(call(U.comp_tr, root), t_collider);
    int best = -1, above = -1;
    float ba = 1e12f, bd = 1e9f, r[4], br[4], ar[4];
    for (int i = 0; i < arr_len(cs); i++)
    {
        void *c = arr_at(cs, i);
        if (!active(go_of(c)) || !coll_rect(c, r, NULL)) continue;
        float area = (r[2] - r[0]) * (r[3] - r[1]);
        if (area > scr_w * scr_h * 0.35f || r[2] - r[0] > 180 * k || r[3] - r[1] > 120 * k) continue;   // a bar or panel, not a button
        if (cx >= r[0] && cx <= r[2] && cy >= r[1] && cy <= r[3]) { if (area < ba) { ba = area; best = i; memcpy(br, r, sizeof r); } }
        else if (cx >= r[0] && cx <= r[2] && r[3] <= y0 + 4 * k && y0 - r[3] < 50 * k)
        { float d = y0 - r[3]; if (d < bd) { bd = d; above = i; memcpy(ar, r, sizeof r); } }
    }
    if (best >= 0) { memcpy(out, br, sizeof br); return 1; }
    if (above >= 0) { memcpy(out, ar, sizeof ar); return 1; }
    return 0;
}

static void gameover_tick(int fresh)
{
    static double tl;
    double t = now();
    if (!fresh && t - tl < 0.3) return;
    tl = t;
    void *scr = cached_screen("GameoverUI");
    static const char ic[3] = { 'A', 'B', 'Y' };
    static const short fx[3] = { 465, 231, 309 };
    int ni = 0;
    for (int i = 0; i < 3; i++)
    {
        void *lab = scr && f_go_lab[i] ? ofield(scr, f_go_lab[i]) : NULL;
        go_has[i] = lab && button_for_label(scr, lab, go_r[i]);
        if (fresh && go_has[i]) fprintf(stderr, "[subway] game over %c: %.0f,%.0f-%.0f,%.0f\n", ic[i], go_r[i][0], go_r[i][1], go_r[i][2], go_r[i][3]);
        if (go_has[i]) icons[ni++] = (struct icon){ (short)(go_r[i][2] - 6), (short)(go_r[i][3] - 6), ic[i] };
        else icons[ni++] = (struct icon){ (short)(fx[i] * scr_w / 640), (short)(454 * scr_h / 480), ic[i] };
    }
    n_icons = ni;
    if (fresh) fprintf(stderr, "[subway] game over: play %d home %d boosts %d\n", go_has[0], go_has[1], go_has[2]);
}

static void saveme_tick(int fresh)
{
    static double tl;
    double t = now();
    if (!fresh && t - tl < 0.5) return;
    tl = t;
    void *scr = cached_screen("SaveMePopup");
    void *lab = scr && f_sm_lab ? ofield(scr, f_sm_lab) : NULL;
    float r[4];
    if (lab && button_for_label(scr, lab, r)) icons[0] = (struct icon){ (short)((r[0] + r[2]) / 2), (short)((r[1] + r[3]) / 2 + 14), 'X' };
    else icons[0] = (struct icon){ (short)(318 * scr_w / 640), (short)(276 * scr_h / 480), 'X' };
    n_icons = 1;
}

/* the battery saver: 30 fps instead of 45, kept in battery_saver beside ua_host until turned off */
void framerate_force(int fps);
static void saver_apply(void)
{
    int f = saver_on ? 30 : fps_base > 0 ? fps_base : 45;
    fps_want = f;
    framerate_force(f);
    fprintf(stderr, "[subway] battery saver %s: %d fps\n", saver_on ? "on" : "off", f);
}

static void saver_init(void)
{
    fps_base = getenv("UA_FRAME_RATE") ? atoi(getenv("UA_FRAME_RATE")) : 45;
    if (fps_base <= 30) fps_base = 45;                          // the old saver setting (30) counts as on
    saver_on = access("battery_saver", F_OK) == 0 || (getenv("UA_FRAME_RATE") && atoi(getenv("UA_FRAME_RATE")) == 30);
    if (saver_on) saver_apply();
}

static void saver_texts(void *row)
{
    if (!row) return;
    void *labs = children(row, t_label);
    for (int i = 0; i < arr_len(labs); i++)
    {
        void *l = arr_at(labs, i);
        char tx[64];
        cstr(call(m_label_text, l), tx, sizeof tx);
        char lo[64];
        snprintf(lo, sizeof lo, "%s", tx);
        lower(lo);
        int desc = strstr(lo, "affects") || strstr(lo, "only") || strstr(lo, "longer") || strlen(tx) > 22;
        const char *nt = !desc ? (saver_on ? "Battery Saver: ON" : "Battery Saver: OFF") : "30 fps, for a longer battery life";
        if (strcmp(tx, nt)) call1(m_label_settext, l, mstr(nt));
    }
    void *sps = children(row, t_sprite);
    for (int i = 0; i < arr_len(sps); i++)
    {
        char nm[48];
        cstr(call(m_sp_name, arr_at(sps, i)), nm, sizeof nm);
        lower(nm);
        if (strstr(nm, "off") || strstr(nm, "cross") || strstr(nm, "disable"))
        { uint8_t en = !saver_on; call1(m_beh_enable, arr_at(sps, i), &en); }
    }
}

// a sprite of the settings' atlas that suits a battery saver (the first name that fits, in this order)
static void saver_icon(void *row)
{
    void *sps = children(row, t_sprite);
    void *icon = NULL, *atlas = NULL;
    for (int i = 0; i < arr_len(sps); i++)
    {
        char nm[48];
        cstr(call(m_sp_name, arr_at(sps, i)), nm, sizeof nm);
        fprintf(stderr, "[subway] saver row sprite %d: '%s'\n", i, nm);
        lower(nm);
        if (strstr(nm, "music") || strstr(nm, "note")) { icon = arr_at(sps, i); atlas = call(m_sp_atlas, icon); }
    }
    if (!icon || !atlas || !m_atlas_list || !f_sd_name) return;
    void *list = call(m_atlas_list, atlas);
    if (!list) return;
    void *arr = *(void **)((char *)list + 8);
    int n = *(int *)((char *)list + 12);
    static const char *const want[] = { "battery", "energy", "power", "bolt", "lightning", "flash", "stopwatch", "clock", "timer", "speed", "boost", NULL };
    char pick[64] = "";
    for (int w = 0; want[w] && !pick[0]; w++)
        for (int i = 0; i < n && !pick[0]; i++)
        {
            char nm[64], lo[64];
            cstr(ofield(arr_at(arr, i), f_sd_name), nm, sizeof nm);
            snprintf(lo, sizeof lo, "%s", nm);
            lower(lo);
            if (strstr(lo, want[w]) && !strstr(lo, "off")) snprintf(pick, sizeof pick, "%s", nm);
        }
    {   // the atlas's names, for picking by hand later
        char line[600] = "";
        for (int i = 0; i < n; i++)
        {
            char nm[64];
            cstr(ofield(arr_at(arr, i), f_sd_name), nm, sizeof nm);
            if (strlen(line) + strlen(nm) + 2 > sizeof line - 1) { fprintf(stderr, "[subway] atlas: %s\n", line); line[0] = 0; }
            strcat(line, nm); strcat(line, " ");
        }
        if (line[0]) fprintf(stderr, "[subway] atlas: %s\n", line);
    }
    fprintf(stderr, "[subway] saver icon: %s\n", pick[0] ? pick : "(none fits; the music one stays)");
    if (pick[0]) call1(m_sp_setname, icon, mstr(pick));
}

// the table's row that holds a component of this type (the table's direct child above it)
static void *row_of(void *ttr, void *type)
{
    void *cs = children(ttr, type);
    if (!arr_len(cs)) return NULL;
    void *tr = call(U.comp_tr, arr_at(cs, 0));
    for (int up = 0; tr && up < 8; up++)
    {
        void *p = call(U.tr_parent, tr);
        if (p == ttr) return tr;
        tr = p;
    }
    return NULL;
}

static int saver_row(void *table)
{
    if (!table || !m_inst || !m_setparent || !t_musicbtn || !t_privbtn) return 0;
    void *ttr = call(U.comp_tr, table);
    int cnt = integer(U.tr_count, ttr, 0);
    for (int i = 0; i < cnt; i++)
    {   // already there (this popup was opened before)
        void *c = call1(U.tr_child, ttr, &i);
        char nm[48];
        name_of(go_of(c), nm, sizeof nm);
        void *cc = children(c, t_collider);
        char cn[48] = "";
        if (arr_len(cc)) name_of(go_of(arr_at(cc, 0)), cn, sizeof cn);
        if (strstr(nm, "batterysaver") || strstr(cn, "batterysaver")) { void *cs = children(c, t_collider); saver_col_go = arr_len(cs) ? go_of(arr_at(cs, 0)) : NULL; saver_texts(c); return 0; }
    }
    void *music = row_of(ttr, t_musicbtn), *priv = row_of(ttr, t_privbtn);
    if (!music || !priv) { fprintf(stderr, "[subway] saver: rows not found (music %p privacy %p)\n", music, priv); return 0; }
    void *clone = call1(m_inst, NULL, go_of(music));
    void *ctr = clone ? call(U.go_tr, clone) : NULL;
    if (!ctr) return 0;
    uint8_t no = 0;
    void *exc = NULL, *args[2] = { ttr, &no };
    I.invoke(m_setparent, ctr, args, &exc);
    // its own scripts away: the music toggle and any localizer that would put the texts back
    void *mb = children(ctr, t_musicbtn);
    for (int i = 0; i < arr_len(mb); i++) call1(m_destroy, NULL, arr_at(mb, i));
    void *lz = t_localize ? children(ctr, t_localize) : NULL;
    for (int i = 0; i < arr_len(lz); i++) call1(m_destroy, NULL, arr_at(lz, i));
    // its place: just before the privacy row (by order, and by name when the table sorts by name)
    int pi = integer(m_getsibling, priv, cnt);
    call1(m_sibling, ctr, &pi);
    char pn[48];
    name_of(go_of(priv), pn, sizeof pn);
    int sorting = 0;
    if (f_tbl_sorting && I.field_get) I.field_get(table, f_tbl_sorting, &sorting);
    if (sorting == 1)
    {   // alphabetic: the clone takes the privacy row's name, and that row goes just after it
        char nn[64];
        call1(m_setname, clone, mstr(pn));
        snprintf(nn, sizeof nn, "%s~", pn);
        call1(m_setname, go_of(priv), mstr(nn));
        // and the clone is still known by a child named for it
    }
    else call1(m_setname, clone, mstr("batterysaver"));
    void *cs = children(ctr, t_collider);
    saver_col_go = arr_len(cs) ? go_of(arr_at(cs, 0)) : NULL;
    if (saver_col_go && sorting == 1) call1(m_setname, saver_col_go, mstr("batterysaver"));
    saver_icon(ctr);
    saver_texts(ctr);
    fprintf(stderr, "[subway] saver: row added before '%s' (table sorting %d)\n", pn, sorting);
    return 1;
}

static int saver_tap(void *col)
{
    if (!col || !saver_col_go || go_of(col) != saver_col_go) return 0;
    saver_on = !saver_on;
    if (saver_on) { FILE *f = fopen("battery_saver", "w"); if (f) { fputs("on\n", f); fclose(f); } }
    else unlink("battery_saver");
    saver_apply();
    void *tr = call(U.go_tr, saver_col_go);
    for (int up = 0; tr && up < 6; up++)
    {   // the row: the collider's ancestor right under the table
        void *p = call(U.tr_parent, tr);
        void *pp = p ? call(U.tr_parent, p) : NULL;
        char nm[48];
        name_of(pp ? go_of(pp) : NULL, nm, sizeof nm);
        if (!p) break;
        tr = p;
        (void)nm;
    }
    saver_texts(call(U.go_tr, saver_col_go));
    return 1;
}

// the pause button of the run (a GameObject), for START
static void pb_measure(void)
{
    void *ig = cached_screen("IngameUI");
    void *pbn = ig && f_ig_pause ? ofield(ig, f_ig_pause) : NULL;
    pb_has = pbn && rect_of_comp(call(U.go_tr, pbn), pb_r);
}
