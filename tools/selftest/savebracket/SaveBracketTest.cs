// Offline self-check of SaveBracket.cs (run.ts). Stubs stand in for the game types and for FreezeSwap / AtlasNative;
// SaveOrig / TravelOrig are not swapped here, so their stub result 14 stands for "EA's body ran".
using System;
using System.Collections.Generic;

namespace Sims3.SimIFace
{
    public class LoadSaveFileInfo { }
    public static class LoadSaveManager { }
    public enum WorldName { Undefined }
}
namespace Sims3.Gameplay.Actors { public class Sim { } }
namespace Sims3.Gameplay.CAS { public class Household { } }

namespace Atlas
{
    public static class FreezeSwap
    {
        public static int Patches;
        public static string Patch(Type t, string name, Type[] args, Type hook, string hookName, string origName) { Patches++; return null; }
    }
    public static class AtlasNative
    {
        public static readonly List<string> Lines = new List<string>();
        public static void Say(string s) { Lines.Add(s); }
        public static readonly List<string> Notices = new List<string>();
        public static void Notice(string s) { Notices.Add(s); }
    }

    static class SaveBracketTest
    {
        static int sChecks, sFails;
        static void Chk(bool ok, string what) { sChecks++; if (!ok) { sFails++; Console.WriteLine("FAIL " + what); } }
        static bool Logged(string part) { foreach (string l in AtlasNative.Lines) if (l.Contains(part)) return true; return false; }

        static int Main()
        {
            List<string> calls = new List<string>();
            uint gateA = 0, gateB = 0; bool throwA = false;
            Chk(SaveBracket.Register("freeze", 20, delegate(string k, bool t) { calls.Add("pre20"); return "tok20"; },
                delegate(object tok, string k, uint r) { calls.Add("post20:" + tok + ":" + r); }) == null, "register: swaps in");
            Chk(SaveBracket.Register("loadA", 10, delegate(string k, bool t) { calls.Add("pre10"); return null; },
                delegate(object tok, string k, uint r) { calls.Add("post10"); }) == null, "register second handler");
            // the frozen park (docs/042): order 15 = unpark before freeze releases, park again after freeze held again
            Chk(SaveBracket.Register("park", 15, delegate(string k, bool t) { calls.Add("pre15"); return "tok15"; },
                delegate(object tok, string k, uint r) { calls.Add("post15:" + tok); }) == null, "register park handler");
            Chk(SaveBracket.RegisterGate("b", 20, delegate(string k, Sims3.SimIFace.LoadSaveFileInfo i, bool t) { calls.Add("gateB:" + k); return gateB; }) == null, "register gate b");
            Chk(SaveBracket.RegisterGate("a", 10, delegate(string k, Sims3.SimIFace.LoadSaveFileInfo i, bool t) { calls.Add("gateA:" + k + ":" + (i != null)); if (throwA) throw new InvalidOperationException(); return gateA; }) == null, "register gate a");
            Chk(SaveBracket.RegisterGate("a", 5, null) == null, "same gate name twice: kept once");
            Chk(FreezeSwap.Patches == 3, "the three methods swapped once (SaveGame, SaveTravel, FinalBoardingCall)");

            Sims3.SimIFace.LoadSaveFileInfo info = new Sims3.SimIFace.LoadSaveFileInfo();
            calls.Clear();
            Chk(SaveBracket.SaveHook(info, false) == 14, "all gates 0: EA's body runs");
            Chk(string.Join(",", calls.ToArray()) == "gateA:save:True,gateB:save,pre10,pre15,pre20,post20:tok20:14,post15:tok15,post10", "order: gates by order, then Pre up, Post down: " + string.Join(",", calls.ToArray()));

            calls.Clear(); gateA = SaveBracket.kRefuseCode; gateB = 7;
            Chk(SaveBracket.SaveHook(info, false) == SaveBracket.kRefuseCode, "first nonzero gate code is EA's result");
            Chk(string.Join(",", calls.ToArray()) == "gateA:save:True", "refused: no later gate, no Pre, no EA body, no Post");
            Chk(Logged("gate-refused gate=a kind=save code=4281420"), "refusal logged");

            calls.Clear(); gateA = 0;
            Chk(SaveBracket.SaveHook(info, true) == 7, "second gate refuses a save while travelling (OptionsModel path)");

            calls.Clear(); gateA = SaveBracket.kRefuseCode; gateB = 0;
            Chk(SaveBracket.TravelHook() == 14, "travel save: cannot be refused, EA's body runs");
            Chk(string.Join(",", calls.ToArray()) == "gateA:travel-save:False,gateB:travel-save,pre10,pre15,pre20,post20:tok20:14,post15:tok15,post10", "travel save: gates asked, handlers run: " + string.Join(",", calls.ToArray()));
            Chk(Logged("travel-unrefusable gate=a code=4281420"), "travel-unrefusable logged");

            // F9 (G-635): a throwing gate refuses a save (no handler, no EA body) and is only logged on a travel save
            calls.Clear(); throwA = true; gateA = 0;
            Chk(SaveBracket.SaveHook(info, false) == SaveBracket.kRefuseCode && Logged("bracket-error gate a save: InvalidOperationException (refused)")
                && string.Join(",", calls.ToArray()) == "gateA:save:True", "a throwing gate is logged and refuses the save");
            calls.Clear();
            Chk(SaveBracket.TravelHook() == 14 && Logged("bracket-error gate a travel-save: InvalidOperationException (a travel save cannot be refused)"), "a throwing gate on a travel save: logged, saved");
            throwA = false;

            // F7 (G-634): the trip is refused where its travel save could not be; EA's own false is kept, our gates run after it
            calls.Clear(); gateA = 0; gateB = 0;
            Chk(SaveBracket.BoardHook(null, null, Sims3.SimIFace.WorldName.Undefined, false) == false && calls.Count == 0, "EA refuses the trip: no gate asked");
            calls.Clear(); gateB = SaveBracket.kRefuseCode;
            Chk(SaveBracket.TripGate() == SaveBracket.kRefuseCode && string.Join(",", calls.ToArray()) == "gateA:travel-start:False,gateB:travel-start" && Logged("trip-refused gate=b code=4281420"),
                "a gate refusing the travel save refuses the trip (no Pre, no save): " + string.Join(",", calls.ToArray()));
            Chk(AtlasNative.Notices.Count == 1 && AtlasNative.Notices[0].Contains("(b;"), "one player notice names the gate");
            calls.Clear(); throwA = true; gateB = 0;
            Chk(SaveBracket.TripGate() == SaveBracket.kRefuseCode && Logged("bracket-error gate a travel-start: InvalidOperationException (refused)"), "a throwing gate refuses the trip");
            calls.Clear(); throwA = false;
            Chk(SaveBracket.TripGate() == 0 && string.Join(",", calls.ToArray()) == "gateA:travel-start:False,gateB:travel-start", "all gates 0: the trip goes on");

            string st = SaveBracket.Status();
            Chk(st.StartsWith("SaveGame ok, SaveTravel ok, travel start ok; gates a(10) b(20); handlers loadA(10) park(15) freeze(20); refused 3, trips refused 2, travel-unrefusable 1, gate errors 3"), "status: " + st);

            Console.WriteLine("savebracket selftest: " + (sFails == 0 ? "PASS" : "FAIL") + " (" + sChecks + " checks, " + sFails + " failed)");
            return sFails == 0 ? 0 : 1;
        }
    }
}
