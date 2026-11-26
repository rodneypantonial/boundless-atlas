// Holder scan of the far description store (docs/045 §3.6, rule "anything holding a reference keeps a Sim resident").
// R's roots (relationships, genealogy, careers, partners, roles, urnstones) do not cover every holder: situations,
// opportunities, memories, wishes, rosters, photographs, other mods. This pass finds every SimDescription held by a
// field of a game or mod class and pins it, whatever the holder:
//   - every static field of every loaded game / mod assembly (two levels into the classes it holds);
//   - every live game object (one level into the classes its fields hold);
//   - every description of a household (two levels into its managers), except references to its own household.
// A field counts when its type is SimDescription or IMiniSimDescription, an array of them, or a generic collection
// whose type arguments include one (keys and values of a dictionary). Tables are built once per type by reflection.
// Skipped on purpose: EA's registries that the removal itself clears (Household.sHouseholdList, Relationship.
// sAllRelationships through RemoveSimDescriptionRelationships, SimDescription.sLoadedSimDescriptions through Dispose).
// A static collection holding more than half of all descriptions and not in that list is a registry nobody has
// checked: logged once by name (atlas:fd holder-registry) and the pass refuses (all resident) until it is reviewed.
// Over kMaxVisits objects the pass refuses too (unknown = resident).
using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.CompilerServices;
using Sims3.Gameplay.Abstracts;
using Sims3.Gameplay.CAS;
using Sims3.Gameplay.Core;
using Sims3.Gameplay.Socializing;
using Sims3.UI.CAS;

namespace Atlas
{
    static class Holders
    {
        const int kMaxVisits = 400000;
        const BindingFlags kInst = BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
        const BindingFlags kStat = BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;

        sealed class RefEq : IEqualityComparer<object>
        {
            public new bool Equals(object a, object b) { return ReferenceEquals(a, b); }
            public int GetHashCode(object o) { return RuntimeHelpers.GetHashCode(o); }
        }

        // per type: fields that hold descriptions (Held) and fields that hold game classes to look into (Inner)
        sealed class Table { public List<FieldInfo> Held = new List<FieldInfo>(), Inner = new List<FieldInfo>(); }
        static readonly Dictionary<Type, Table> sTables = new Dictionary<Type, Table>();
        static readonly Dictionary<Assembly, bool> sGame = new Dictionary<Assembly, bool>();
        static List<FieldInfo> sStatics;
        static readonly Dictionary<string, bool> sToldRegistry = new Dictionary<string, bool>();
        static readonly string[] kSkip = { "Household.sHouseholdList", "Relationship.sAllRelationships", "SimDescription.sLoadedSimDescriptions" };

        static bool Game(Assembly a)
        {
            bool g;
            if (sGame.TryGetValue(a, out g)) return g;
            string n = a.GetName().Name;
            g = !(n == "mscorlib" || n.StartsWith("System") || n == "SimIFace" || n == "ScriptCore" || n == "AtlasMod" || n == "Sims3Metadata");
            sGame[a] = g;
            return g;
        }

        internal static bool IsDesc(Type t) { return t == typeof(SimDescription) || t == typeof(IMiniSimDescription); }

        // the type holds descriptions directly (a field, an array or a collection of them)
        internal static bool Holds(Type t)
        {
            if (IsDesc(t)) return true;
            if (t.IsArray) return IsDesc(t.GetElementType());
            if (t.IsGenericType) foreach (Type a in t.GetGenericArguments()) if (IsDesc(a)) return true;
            return false;
        }

        // a class of a game or mod assembly worth looking into (or a collection / array of them)
        static bool Inner(Type t)
        {
            if (t.IsArray) return Inner(t.GetElementType());
            if (t.IsGenericType) { foreach (Type a in t.GetGenericArguments()) if (Inner(a)) return true; return false; }
            return t.IsClass && t != typeof(string) && !IsDesc(t) && !typeof(Delegate).IsAssignableFrom(t) && Game(t.Assembly)
                && t != typeof(Household) && t != typeof(Relationship) && t != typeof(Genealogy) && t != typeof(MiniSimDescription);
        }

        static Table TableOf(Type t)
        {
            Table tb;
            if (sTables.TryGetValue(t, out tb)) return tb;
            tb = new Table();
            for (Type x = t; x != null && x != typeof(object); x = x.BaseType)
            {
                if (!Game(x.Assembly)) continue;
                foreach (FieldInfo f in x.GetFields(kInst))
                {
                    if (Holds(f.FieldType)) tb.Held.Add(f);
                    else if (Inner(f.FieldType)) tb.Inner.Add(f);
                }
            }
            sTables[t] = tb;
            return tb;
        }

        static List<FieldInfo> Statics()
        {
            if (sStatics != null) return sStatics;
            List<FieldInfo> r = new List<FieldInfo>();
            foreach (Assembly a in AppDomain.CurrentDomain.GetAssemblies())
            {
                if (!Game(a)) continue;
                Type[] ts;
                try { ts = a.GetTypes(); } catch (Exception) { continue; }
                foreach (Type t in ts)
                {
                    if (t.IsGenericTypeDefinition) continue;
                    FieldInfo[] fs;
                    try { fs = t.GetFields(kStat); } catch (Exception) { continue; }
                    foreach (FieldInfo f in fs)
                    {
                        if (f.IsLiteral || Array.IndexOf(kSkip, t.Name + "." + f.Name) >= 0) continue;
                        if (Holds(f.FieldType) || Inner(f.FieldType)) r.Add(f);
                    }
                }
            }
            sStatics = r;
            return r;
        }

        // walk state of one pass
        sealed class Walk
        {
            public Dictionary<object, bool> Seen = new Dictionary<object, bool>(new RefEq());
            public Action<SimDescription> Pin; public Household Own; public int Visits; public bool Over;
        }

        static void Desc(Walk w, object v)
        {
            SimDescription d = v as SimDescription;
            if (d != null && (w.Own == null || d.Household != w.Own)) w.Pin(d);
        }

        static void HeldValue(Walk w, object v)
        {
            if (v == null) return;
            if (v is SimDescription || v is IMiniSimDescription) { Desc(w, v); return; }
            IDictionary dict = v as IDictionary;
            if (dict != null) { foreach (DictionaryEntry e in dict) { Desc(w, e.Key); Desc(w, e.Value); } return; }
            IEnumerable en = v as IEnumerable;
            if (en != null) foreach (object o in en) Desc(w, o);
        }

        static void Visit(Walk w, object o, int depth)
        {
            if (o == null || w.Over || o is SimDescription) return;  // descriptions are roots of their own
            if (w.Seen.ContainsKey(o)) return;
            w.Seen[o] = true;
            if (++w.Visits > kMaxVisits) { w.Over = true; return; }
            IDictionary dict = o as IDictionary;
            if (dict != null) { foreach (DictionaryEntry e in dict) { Visit(w, e.Key, depth); Visit(w, e.Value, depth); } return; }
            if (!(o is string))
            {
                IEnumerable en = o as IEnumerable;
                if (en != null && !Game(o.GetType().Assembly)) { foreach (object x in en) Visit(w, x, depth); return; }
            }
            if (!Game(o.GetType().Assembly)) return;
            Table tb = TableOf(o.GetType());
            foreach (FieldInfo f in tb.Held) HeldValue(w, f.GetValue(o));
            if (depth > 0) foreach (FieldInfo f in tb.Inner) Visit(w, f.GetValue(o), depth - 1);
        }

        // null when done; else why the pass cannot trust it (the caller keeps everything resident)
        internal static string Scan(IEnumerable<SimDescription> all, Action<SimDescription> pin)
        {
            int total = 0;
            foreach (SimDescription d in all) total++;
            Walk w = new Walk(); w.Pin = pin;
            foreach (FieldInfo f in Statics())
            {
                object v;
                try { v = f.GetValue(null); } catch (Exception) { continue; }
                if (v == null) continue;
                if (Holds(f.FieldType))
                {
                    ICollection c = v as ICollection;
                    if (c != null && total > 8 && c.Count * 2 > total)
                    {
                        string name = f.DeclaringType.FullName + "." + f.Name;
                        if (!sToldRegistry.ContainsKey(name)) { sToldRegistry[name] = true; FarDesc.Say("atlas:fd holder-registry " + name + " holds " + c.Count + " of " + total + " descriptions: not reviewed"); }
                        return "registry " + name;
                    }
                    HeldValue(w, v);
                }
                else Visit(w, v, 2);
            }
            foreach (GameObject g in Sims3.Gameplay.Queries.GetObjects<GameObject>()) Visit(w, g, 1);
            foreach (SimDescription d in all)
            {
                w.Own = d.Household;
                Table tb = TableOf(d.GetType());
                foreach (FieldInfo f in tb.Held) HeldValue(w, f.GetValue(d));
                foreach (FieldInfo f in tb.Inner) Visit(w, f.GetValue(d), 2);
                if (w.Over) break;
            }
            return w.Over ? "over " + kMaxVisits + " objects" : null;
        }

        internal static void Reset() { sToldRegistry.Clear(); }
    }
}
