// Managed method swap for the Atlas script mod: the mechanism of sims3-modernization ts3fixes (mods/ts3fixes/src/Fixes.cs
// SwapMethod / KeepVirtual / KeepAccess / Patch, SavedStacks.cs StubDirect), ported with its refusals. A hook's MonoMethod
// header is copied over the game method before the interpreter compiles it; the hook calls the original through an
// instance stub on its own class that received the original's header. A method already swapped by ts3fixes chains: our
// stub then receives ts3fixes' hook body, which calls its own stub.
//
// Refused, as in ts3fixes: a method already compiled, a signature mismatch (void vs value, stack argument count), a body
// the IL transform inlines at its call sites (docs/293 there: a swap would move saved task frames), a body-less method,
// and the same hook twice. A refusal is logged by the caller and that guard stays out.
//
// Limit: a swap is safe only while no hooked method yields (a task frame saved inside a swapped body would resume in the
// other body). Every Atlas hook so far is a non-yielding body; check that before adding one. Note for s3: its AutShadow
// needs an allow-list entry for Autonomy.Update (swapped here) before AutShadow ships ON (docs/022 §11.4 to-do).
using System;
using System.Collections.Generic;
using System.Reflection;
using System.Runtime.InteropServices;

namespace Atlas
{
    public static class FreezeSwap
    {
        const int kMethodHeader = 40, kNameOffset = 0x18, kSlotOffset = 0x1C;
        const BindingFlags kAll = BindingFlags.Instance | BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
        static readonly List<IntPtr> sDone = new List<IntPtr>();

        // null when the swap went in, else the reason it was refused
        public static string Patch(Type target, string method, Type[] args, Type hook, string replacement, string stub)
        {
            try
            {
                if (target == null) return "type not found";
                MethodInfo t = args == null ? target.GetMethod(method, kAll) : target.GetMethod(method, kAll, null, args, null);
                MethodInfo r = hook.GetMethod(replacement, kAll), s = stub != null ? hook.GetMethod(stub, kAll) : null;
                if (t == null) return "method not found";
                if (r == null || (stub != null && s == null)) return "hook method not found";
                if (Compiled(t)) return "already compiled";
                if (sDone.Contains(t.MethodHandle.Value)) return "patched twice";
                string why = SigCheck(t, r) ?? (s != null ? SigCheck(t, s) : null) ?? NoBody(t) ?? NoBody(r) ?? (s != null ? NoBody(s) : null);
                if (why != null) return why;
                if (InlinedShape(t) != 0) return "the game inlines this method at its call sites (saved frames would move)";
                if (InlinedShape(r) != 0) return "the hook body would be inlined at the call sites";
                if (s != null) { SwapMethod(s, t); StubDirect(s); }
                SwapMethod(t, r);
                sDone.Add(t.MethodHandle.Value);
                return null;
            }
            catch (Exception e) { return e.GetType().Name + ": " + e.Message; }
        }

        static bool Compiled(MethodInfo t) { return Marshal.ReadInt32(new IntPtr(t.MethodHandle.Value.ToInt32() + 0x14)) != 0; }

        static string SigCheck(MethodInfo t, MethodInfo h)
        {
            bool tv = t.ReturnType == typeof(void), hv = h.ReturnType == typeof(void);
            if (tv != hv) return h.Name + " returns " + h.ReturnType.Name + ", original " + t.ReturnType.Name;
            int tn = t.GetParameters().Length + (t.IsStatic ? 0 : 1), hn = h.GetParameters().Length + (h.IsStatic ? 0 : 1);
            if (tn != hn) return h.Name + " takes " + hn + " stack arguments, original " + tn;
            if (!tv && t.ReturnType.IsValueType != h.ReturnType.IsValueType) return h.Name + " return kind differs";
            return null;
        }

        static string NoBody(MethodInfo m)
        {
            if (m.IsAbstract) return m.Name + " is abstract";
            if ((m.Attributes & MethodAttributes.PinvokeImpl) != 0) return m.Name + " is pinvoke";
            if ((m.GetMethodImplementationFlags() & (MethodImplAttributes.InternalCall | MethodImplAttributes.Runtime | MethodImplAttributes.Native)) != 0) return m.Name + " has no IL";
            return null;
        }

        // ts3fixes InlineShape + InlineShapeMovesLayout, conservative: any of the six inlined shapes refuses
        static int InlinedShape(MethodInfo m)
        {
            try
            {
                MethodBody b = m.GetMethodBody();
                if (b == null) return 0;
                byte[] il = b.GetILAsByteArray();
                if (il == null || il.Length == 0) return 0;
                if (il[0] == 0x2A) return 1;
                if (b.LocalVariables.Count != 0 || b.ExceptionHandlingClauses.Count != 0) return 0;
                int n = il.Length, pc = m.GetParameters().Length;
                if (n == 6 && pc == 0 && il[0] == 0x7E && il[5] == 0x2A) return 2;
                if (n == 7 && pc == 0 && il[0] == 2 && il[1] == 0x7B && il[6] == 0x2A) return 3;
                if (n == 8 && pc == 1 && il[0] == 2 && il[1] == 3 && il[2] == 0x7D && il[7] == 0x2A) return 4;
                if (n == 8 && pc == 0 && il[0] == 0xFE && il[1] == 0x13 && il[2] == 0x7E && il[7] == 0x2A) return 5;
                if (n == 11 && pc == 0 && il[0] == 0x7E && il[5] == 0x7B && il[10] == 0x2A) return 6;
                return 0;
            }
            catch (Exception) { return 0; }
        }

        static void SwapMethod(MethodBase original, MethodBase replacement)
        {
            IntPtr o = original.MethodHandle.Value, r = replacement.MethodHandle.Value;
            byte[] saved = new byte[kMethodHeader], repl = new byte[kMethodHeader];
            Marshal.Copy(o, saved, 0, kMethodHeader);
            Marshal.Copy(r, repl, 0, kMethodHeader);
            // a virtual original keeps its flags word and vtable slot (ts3fixes docs/536)
            if ((BitConverter.ToUInt16(saved, 0) & (ushort)MethodAttributes.Virtual) != 0)
            {
                repl[0] = saved[0]; repl[1] = saved[1];
                int slot = (BitConverter.ToInt32(repl, kSlotOffset) & 0xFFF) | (BitConverter.ToInt32(saved, kSlotOffset) & ~0xFFF);
                Array.Copy(BitConverter.GetBytes(slot), 0, repl, kSlotOffset, 4);
            }
            const int access = (int)MethodAttributes.MemberAccessMask;  // the original keeps its access bits
            repl[0] = (byte)((repl[0] & ~access) | (saved[0] & access));
            Marshal.Copy(repl, 0, o, kNameOffset);
            Marshal.Copy(repl, kNameOffset + 4, new IntPtr(o.ToInt32() + kNameOffset + 4), kMethodHeader - kNameOffset - 4);
        }

        // a stub is only called directly and lives in the hook's class: not virtual, no slot
        static void StubDirect(MethodBase stub)
        {
            IntPtr m = stub.MethodHandle.Value;
            Marshal.WriteInt16(m, (short)(Marshal.ReadInt16(m) & ~(int)MethodAttributes.Virtual));
            IntPtr s = new IntPtr(m.ToInt32() + kSlotOffset);
            Marshal.WriteInt32(s, Marshal.ReadInt32(s) | ~0xFFF);
        }
    }
}
