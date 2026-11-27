using System;

namespace Atlas
{
    // P1 seed (PagedLots.Seed): may the writer's visited table be filled through this Add? Pure, offline-tested
    // (tools/selftest/seedbind). ts3fixes swaps ScriptCore.ReferenceHashtable.Add by copying its hook's method header into
    // EA's method, class word included, so the MethodInfo's DeclaringType reads as the hook (EA 1.69 in game 2026-11-27:
    // "Add(object, int) on Ts3Fixes.Fixes+RefTableHook"). The hook body runs with `this` = the real table (ts3fixes
    // RefTable.cs), so a delegate closed over the table is the call EA's own callers make. Only that known hook is accepted.
    public static class SeedBindCore
    {
        public const string kRefTableHook = "Ts3Fixes.Fixes+RefTableHook";

        // null when ok, else why not: field = mVisited's declared type, value = its value's type, declaring = Add's DeclaringType
        public static string AddShape(Type field, Type value, Type declaring)
        {
            if (field == null) return "mVisited not found";
            if (value == null) return "mVisited is null";
            if (!field.IsAssignableFrom(value)) return "mVisited value " + value.FullName + " is not a " + field.FullName;
            if (declaring == null) return "Add(object, int) not found on " + field.FullName;
            if (declaring.IsAssignableFrom(value)) return null;  // EA's own method, no swap
            if (declaring.FullName == kRefTableHook) return null;  // ts3fixes' swap: header copied, body expects the real table
            return "Add(object, int) declared on " + declaring.FullName + ", neither " + field.FullName + " nor the known ts3fixes hook";
        }
    }
}
