namespace Atlas
{
    // Fail-closed rules for a group that is not registered (G-686). Pure, offline-tested (tools/selftest/guard).
    // has = AtlasNative.Has(group); wanted = AtlasNative.Wanted(group) (the group's own atlas.ini switch, read by atlas.asi).
    public static class GuardCore
    {
        // A save gate (born, region store): switch off and not registered plays as vanilla (allow); switch on but not
        // registered refuses, since the save would lack the born or region state the switch promised.
        public static bool SaveRefused(bool has, bool wanted) { return !has && wanted; }

        // A world larger than any EA world (2048 m a side) was made with Atlas: EA's own paths may garble it.
        // shortcut: size only; the script half cannot see Atlas's sidecar files without the native calls it is missing.
        public const float kVanillaMaxM = 2048f;
        public static bool AtlasWorld(float w, float h) { return w > kVanillaMaxM || h > kVanillaMaxM; }

        // BeginLoadObjects hook: 0 EA's body, 1 our armed reader, 2 refuse (reader armed but its calls are gone, Atlas world).
        public const int kEa = 0, kOurs = 1, kRefuse = 2;
        public static int ReaderPath(bool armed, bool has, bool atlasWorld)
        {
            if (!armed) return kEa;
            if (has) return kOurs;
            return atlasWorld ? kRefuse : kEa;
        }
    }
}
