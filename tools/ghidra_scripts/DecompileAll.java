// Headless helper: decompile every function in the program into one text file so the
// analysis can be searched with grep. Output goes to the path given as the first script
// argument (must be under analysis/, which is git-ignored: decompiler dumps are not
// committed). Each function is preceded by a header line with its entry address,
// Ghidra name, size and direct callers. Decompiler output is NOT original source code.
// Usage: analyzeHeadless analysis/ghidra commandos -process comandos.exe -noanalysis \
//          -readOnly -scriptPath tools/ghidra_scripts -postScript DecompileAll.java <out.c>
// @category CEC
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.app.decompiler.parallel.*;
import ghidra.program.model.listing.*;
import ghidra.util.task.TaskMonitor;
import java.io.*;
import java.util.*;

public class DecompileAll extends GhidraScript {
    @Override
    public void run() throws Exception {
        String out = getScriptArgs()[0];
        List<Function> funcs = new ArrayList<>();
        for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
            if (!f.isExternal() && !f.isThunk()) funcs.add(f);
        }
        println("functions to decompile: " + funcs.size());
        DecompileConfigurer cfg = d -> {
            DecompileOptions o = new DecompileOptions();
            o.grabFromProgram(currentProgram);
            d.setOptions(o);
            d.toggleCCode(true);
            d.toggleSyntaxTree(false);
            d.setSimplificationStyle("decompile");
        };
        DecompilerCallback<String> cb = new DecompilerCallback<String>(currentProgram, cfg) {
            @Override
            public String process(DecompileResults r, TaskMonitor m) throws Exception {
                Function f = r.getFunction();
                StringBuilder sb = new StringBuilder();
                sb.append("//@@ FUNC ").append(f.getEntryPoint()).append(' ').append(f.getName())
                  .append(" size=").append(f.getBody().getNumAddresses()).append(" callers=");
                for (Function c : f.getCallingFunctions(m)) sb.append(c.getEntryPoint()).append(',');
                sb.append('\n');
                if (r.decompileCompleted()) sb.append(r.getDecompiledFunction().getC());
                else sb.append("// DECOMPILE FAILED: ").append(r.getErrorMessage()).append('\n');
                return sb.toString();
            }
        };
        cb.setTimeout(60);
        List<String> results = ParallelDecompiler.decompileFunctions(cb, funcs, monitor);
        cb.dispose();
        // results are not guaranteed in input order; sort by header address
        results.sort(Comparator.comparing(s -> s.substring(9, s.indexOf(' ', 9))));
        try (Writer w = new BufferedWriter(new FileWriter(out))) {
            for (String s : results) w.write(s);
        }
        println("wrote " + results.size() + " functions to " + out);
    }
}
