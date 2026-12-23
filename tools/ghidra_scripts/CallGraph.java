// Headless helper: emit every direct CALL/JUMP-to-function reference with the target
// resolved through incremental-link (ILT) jump thunks, so callers of a real function
// can be found even when every call goes through a 0x40xxxx "jmp" stub.
//   CALL <callsite> <callerFuncEntry> <thunkOrDirectTarget> <resolvedTarget>
// Output path = first script argument (under analysis/, git-ignored). Read-only.
// @category CEC
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.*;
import java.io.*;

public class CallGraph extends GhidraScript {
    @Override
    public void run() throws Exception {
        FunctionManager fm = currentProgram.getFunctionManager();
        ReferenceManager rm = currentProgram.getReferenceManager();
        try (PrintWriter w = new PrintWriter(new BufferedWriter(new FileWriter(getScriptArgs()[0])))) {
            AddressIterator src = rm.getReferenceSourceIterator(currentProgram.getMinAddress(), true);
            while (src.hasNext()) {
                Address from = src.next();
                for (Reference r : rm.getReferencesFrom(from)) {
                    if (!r.getReferenceType().isCall()) continue;
                    Function t = fm.getFunctionAt(r.getToAddress());
                    if (t == null) continue;
                    Function res = t;
                    int guard = 0;
                    while (res.isThunk() && guard++ < 8) {
                        Function n = res.getThunkedFunction(false);
                        if (n == null) break;
                        res = n;
                    }
                    Function cf = fm.getFunctionContaining(from);
                    w.println("CALL " + from + " " + (cf == null ? "-" : cf.getEntryPoint()) + " "
                              + t.getEntryPoint() + " " + (res.isExternal() ? res.getName(true) : res.getEntryPoint().toString()));
                }
            }
        }
        println("callgraph written");
    }
}
