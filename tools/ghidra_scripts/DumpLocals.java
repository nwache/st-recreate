// Dumps every function's committed signature and local variables in names.txt form, so a fresh
// import can rebuild them exactly (ApplyNames `sig` / `arg` / `lvar`). Output path is the first
// script arg (default locals_dump.txt).
//
//     sig  <fnaddr> <custom|dynamic> <calling convention> <return storage> <return type>
//     arg  <fnaddr> <ordinal> <storage> <name> <type>
//     lvar <fnaddr> <storage>[@<first use offset>] <name> <type>
//
// Storage is VariableStorage's serialization (`D0:2`, `Stack[-0x6]:2`, `HASH:...`); a register or
// temp local adds the offset of its first use from the entry (one register holds several variables in
// a function). The type is the rest of the line, a data type path (`/short`, `/undefined2 *`).
//
// Why the committed variables rather than the decompiler's output names: the decompiler splits and
// merges variables around what the database already holds, so its temp names (iVar1) and even its
// variables differ with the order renames were committed in. Replaying the database's own variables
// gives a fresh import the decompiler inputs the named one had.
//
// Only functions whose signature or variables someone committed are dumped (source not DEFAULT).
//
//@category Atari.ST
//@menupath Tools.Atari.Dump locals
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Parameter;
import ghidra.program.model.listing.Variable;
import ghidra.program.model.symbol.SourceType;
import java.io.PrintWriter;

public class DumpLocals extends GhidraScript {

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        String out = args.length > 0 ? args[0] : "locals_dump.txt";
        int sigs = 0;
        int params = 0;
        int locals = 0;
        try (PrintWriter w = new PrintWriter(out)) {
            w.println("# Dumped from " + currentProgram.getName()
                    + " by DumpLocals: committed signatures (sig/arg) and locals (lvar), see ApplyNames.");
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                long entry = f.getEntryPoint().getOffset();
                if (f.getSignatureSource() != SourceType.DEFAULT) {
                    Parameter ret = f.getReturn();
                    w.printf("sig 0x%x %s %s %s %s%n", entry, f.hasCustomVariableStorage() ? "custom" : "dynamic",
                            f.getCallingConventionName().replace(" ", ""), storage(ret), ret.getDataType().getPathName());
                    sigs++;
                    for (Parameter p : f.getParameters()) {
                        w.printf("arg 0x%x %d %s %s %s%n", entry, p.getOrdinal(), storage(p), p.getName(),
                                p.getDataType().getPathName());
                        params++;
                    }
                }
                for (Variable v : f.getLocalVariables()) {
                    if (v.getSource() == SourceType.DEFAULT) {
                        continue;
                    }
                    String at = v.getFirstUseOffset() != 0 ? "@" + v.getFirstUseOffset() : "";
                    w.printf("lvar 0x%x %s%s %s %s%n", entry, storage(v), at, v.getName(), v.getDataType().getPathName());
                    locals++;
                }
            }
        }
        println(String.format("dumped %d sig, %d arg, %d lvar -> %s", sigs, params, locals, out));
    }

    /** VariableStorage's serialization: it round-trips through VariableStorage.deserialize. */
    private static String storage(Variable v) {
        return v.getVariableStorage().getSerializationString();
    }
}
