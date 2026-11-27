using System;
using Atlas;

namespace ScriptCore { class ReferenceHashtable { public void Add(object o, int i) { } } class Other { } }
namespace Ts3Fixes { static class Fixes { public class RefTableHook { } public class OtherHook { } } }

static class SeedBindTest
{
    static int n, fail;
    static void Chk(bool c, string what) { n++; if (!c) { fail++; Console.WriteLine("FAIL " + what); } }

    static int Main()
    {
        Type t = typeof(ScriptCore.ReferenceHashtable);
        Chk(SeedBindCore.AddShape(t, t, t) == null, "plain table, EA's Add");
        Chk(SeedBindCore.AddShape(t, t, typeof(Ts3Fixes.Fixes.RefTableHook)) == null, "swapped Add reads as the ts3fixes hook");
        Chk(typeof(Ts3Fixes.Fixes.RefTableHook).FullName == SeedBindCore.kRefTableHook, "hook name matches ts3fixes' nested class");
        Chk(SeedBindCore.AddShape(t, t, typeof(Ts3Fixes.Fixes.OtherHook)) != null, "another hook class refused");
        Chk(SeedBindCore.AddShape(t, t, typeof(ScriptCore.Other)) != null, "unrelated declaring type refused");
        Chk(SeedBindCore.AddShape(t, typeof(ScriptCore.Other), t) != null, "value not a table refused");
        Chk(SeedBindCore.AddShape(t, null, t) != null, "null table refused");
        Chk(SeedBindCore.AddShape(t, t, null) != null, "no Add refused");
        Chk(SeedBindCore.AddShape(null, t, t) != null, "no field refused");
        string why = SeedBindCore.AddShape(t, t, typeof(ScriptCore.Other));
        Chk(why != null && why.Contains("ScriptCore.Other") && why.Contains("ScriptCore.ReferenceHashtable"), "refusal names both types");
        Console.WriteLine("seedbind selftest: " + (fail == 0 ? "PASS" : "FAIL") + " (" + n + " checks, " + fail + " failed)");
        return fail == 0 ? 0 : 1;
    }
}
