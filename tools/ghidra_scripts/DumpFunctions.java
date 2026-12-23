// Headless helper: for each function name or address given as script args, print
// disassembly, decompilation and cross-references. Read-only with respect to the
// binary (operates on the Ghidra project copy only).
// Usage: analyzeHeadless ... -postScript DumpFunctions.java <name|0xaddr> [...]
// @category CEC
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;

public class DumpFunctions extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        DecompInterface di = new DecompInterface();
        di.openProgram(currentProgram);
        FunctionManager fm = currentProgram.getFunctionManager();
        println("PROGRAM " + currentProgram.getName() + " functions=" + fm.getFunctionCount()
                + " lang=" + currentProgram.getLanguageID());
        for (String a : args) {
            Function f = null;
            if (a.startsWith("0x")) {
                Address addr = toAddr(a);
                f = fm.getFunctionContaining(addr);
                if (f == null) { createFunction(addr, null); f = fm.getFunctionAt(addr); }
            } else {
                for (Function g : fm.getFunctions(true)) if (g.getName().equals(a)) { f = g; break; }
            }
            if (f == null) { println("NOTFOUND " + a); continue; }
            println("=== FUNCTION " + f.getName() + " @ " + f.getEntryPoint() + " size=" + f.getBody().getNumAddresses());
            println("--- callers");
            for (Function c : f.getCallingFunctions(monitor)) println("  " + c.getName() + " @ " + c.getEntryPoint());
            println("--- callees");
            for (Function c : f.getCalledFunctions(monitor)) println("  " + c.getName() + " @ " + c.getEntryPoint());
            println("--- xrefs to entry");
            for (Reference r : getReferencesTo(f.getEntryPoint())) println("  " + r.getFromAddress() + " " + r.getReferenceType());
            println("--- disassembly (first 40)");
            InstructionIterator it = currentProgram.getListing().getInstructions(f.getBody(), true);
            int n = 0;
            while (it.hasNext() && n++ < 40) { Instruction i = it.next(); println("  " + i.getAddress() + "  " + i); }
            println("--- decompile");
            DecompileResults res = di.decompileFunction(f, 60, monitor);
            println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : ("DECOMPILE FAILED: " + res.getErrorMessage()));
        }
        di.dispose();
    }
}
