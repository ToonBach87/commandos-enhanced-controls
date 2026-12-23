// Headless helper: write a compact searchable index of the analysed program:
//   SYM  <addr> <name>                      all non-default symbols (RTTI vftables, imports, labels)
//   XREF <to> <from> <type> <fromFunc>       references to every non-default symbol
// Output path is the first script argument (put it under analysis/, which is git-ignored).
// Read-only: the program is opened with -readOnly and nothing is changed.
// @category CEC
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;

public class DumpIndex extends GhidraScript {
    @Override
    public void run() throws Exception {
        String out = getScriptArgs()[0];
        FunctionManager fm = currentProgram.getFunctionManager();
        try (PrintWriter w = new PrintWriter(new BufferedWriter(new FileWriter(out)))) {
            SymbolIterator it = currentProgram.getSymbolTable().getAllSymbols(true);
            while (it.hasNext()) {
                Symbol s = it.next();
                if (s.getSource() == SourceType.DEFAULT) continue;
                String name = s.getName(true);
                w.println("SYM " + s.getAddress() + " " + name.replace(' ', '_'));
                for (Reference r : s.getReferences()) {
                    Function f = fm.getFunctionContaining(r.getFromAddress());
                    w.println("XREF " + s.getAddress() + " " + r.getFromAddress() + " " + r.getReferenceType()
                              + " " + (f == null ? "-" : f.getEntryPoint().toString()) + " " + name.replace(' ', '_'));
                }
            }
        }
        println("index written to " + out);
    }
}
