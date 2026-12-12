/* up_kiloo.c: the Java halves of Kiloo's Unity plugins (Subway Surfers 1.78), answered as a phone
 * without network/accounts answers. Without them DeviceUtility's paths were null and the game's
 * AssetBundleCache type initializer threw, so the first level never loaded.
 *   - com.kiloo.unityplugin.deviceutility.DeviceUtilityBridgeAndroid: paths, locale, versions, memory/disk
 *     (each numeric query registered with the usual return types: whichever the C# asks for matches)
 *   - com.kiloo.unityplugins.localnotifications.LocalNotificationsManager: an instance whose calls do nothing
 *   - com.kiloo.unityplugins.FacebookSession: a closed session */
#include "up_internal.h"

#include <stdlib.h>
#include <string.h>

#define M(c, n, s, f)       fj_method_define(c, n, s, 0, f, NULL)
#define SM(c, n, s, f)      fj_method_define(c, n, s, 1, f, NULL)
#define CLS(c, s)           fj_class_define(c, s)

#define DU  "com/kiloo/unityplugin/deviceutility/DeviceUtilityBridgeAndroid"
#define LNM "com/kiloo/unityplugins/localnotifications/LocalNotificationsManager"
#define FBS "com/kiloo/unityplugins/FacebookSession"
#define UPA "com/kiloo/unityutilities/UnityPluginActivity"
#define FAN "com/kiloo/facebookadsbridge/FacebookAdsNativeBridge"

static const char *envor(const char *k, const char *d) { const char *v = getenv(k); return v && *v ? v : d; }

H(k_void)      { return fj_v(); }
H(k_false)     { return fj_z(0); }
H(du_userdata) { return fj_l(fj_string(UPC.files_dir)); }
H(du_cache)    { return fj_l(fj_string(UPC.cache_dir ? UPC.cache_dir : UPC.files_dir)); }
H(du_extsave)  { return fj_l(fj_string(UPC.external_files_dir ? UPC.external_files_dir : UPC.files_dir)); }
H(du_locale)   { return fj_l(fj_string(envor("SS_LOCALE", "en_US"))); }
H(du_version)  { return fj_l(fj_string("1.78.0")); }
H(du_bundle)   { return fj_l(fj_string("com.kiloo.subwaysurf")); }
H(du_devid)    { return fj_l(fj_string("r36s0000000000000000000000000001")); }
H(du_os)       { return fj_l(fj_string("5.1.1")); }
H(du_api)      { return fj_i(22); }
H(du_vcode)    { return fj_i(132); }
/* memory and disk: generous answers (bytes; the int forms in MB) so no "low space" path is taken */
H(du_big_j)    { return fj_j(512LL * 1024 * 1024); }
H(du_big_i)    { return fj_i(512); }
H(du_big_f)    { return fj_f(512.0f); }
H(du_big_d)    { return fj_d(512.0); }
H(du_batt_f)   { return fj_f(1.0f); }
H(du_batt_i)   { return fj_i(100); }
H(lnm_get)     { return fj_l(fj_new_by_name(LNM, NULL, NULL)); }
H(upa_cur)     { return fj_l(g_activity); }                 /* NotificationsObserver: the Activity (getIntent...) */
H(fan_inst)    { return fj_l(fj_new_by_name(FAN, NULL, NULL)); } /* Facebook native ads: an instance whose calls do nothing */
H(fb_state)    { return fj_l(fj_string("CLOSED")); }

static void numeric(const char *name, int battery)
{
    M(DU, name, "()J", du_big_j);
    M(DU, name, "()I", battery ? du_batt_i : du_big_i);
    M(DU, name, "()F", battery ? du_batt_f : du_big_f);
    M(DU, name, "()D", du_big_d);
}

void up_kiloo_register(void)
{
    CLS(DU, NULL);
    M(DU, "getUserDataPath", "()Ljava/lang/String;", du_userdata);
    M(DU, "getCachePath", "()Ljava/lang/String;", du_cache);
    M(DU, "getAndroidExternalSavePath", "()Ljava/lang/String;", du_extsave);
    M(DU, "getLocale", "()Ljava/lang/String;", du_locale);
    M(DU, "getBundleVersion", "()Ljava/lang/String;", du_version);
    M(DU, "getBundleIdentifier", "()Ljava/lang/String;", du_bundle);
    M(DU, "getDeviceIdentifier", "()Ljava/lang/String;", du_devid);
    M(DU, "getOSVersion", "()Ljava/lang/String;", du_os);
    M(DU, "getAndroidApiLevel", "()I", du_api);
    M(DU, "getAndroidVersionCode", "()I", du_vcode);
    numeric("getDeviceFreeMemory", 0);
    numeric("getDeviceCurrentMemoryUsage", 0);
    numeric("getDeviceMemoryLimit", 0);
    numeric("getFreeDiskSpace", 0);
    numeric("getTotalDiskSpace", 0);
    numeric("getFreeSDCardSpace", 0);
    numeric("getTotalSDCardSpace", 0);
    numeric("getBatteryLevel", 1);
    M(DU, "setDeviceClipBoard", "(Ljava/lang/String;)V", k_void);

    CLS(LNM, NULL);
    SM(LNM, "GetInstance", "()Ljava/lang/Object;", lnm_get);
    SM(LNM, "GetInstance", "()L" LNM ";", lnm_get);

    CLS(FBS, NULL);
    M(FBS, "init", "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)Z", k_false);
    M(FBS, "getState", "()Ljava/lang/String;", fb_state);
    M(FBS, "setLoggingLevel", "(I)V", k_void);

    CLS(UPA, NULL);
    SM(UPA, "getCurrent", "()Ljava/lang/Object;", upa_cur);
    SM(UPA, "getCurrent", "()Landroid/app/Activity;", upa_cur);

    CLS(FAN, NULL);
    SM(FAN, "instance", "()Ljava/lang/Object;", fan_inst);
    SM(FAN, "instance", "()L" FAN ";", fan_inst);
}
