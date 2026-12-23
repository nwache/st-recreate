// Applies a name/comment map to the current program (functions, data labels,
// plate comments, parameter names). Map file path is the first script arg; each
// non-blank, non-'#' line is:
//     fn    <hexaddr> <name>            rename/define a function
//     var   <hexaddr> <name>            label a data address (renames DAT_*)
//     cmt   <hexaddr> <comment ...>     set a plate comment (rest of line)
//     param <hexaddr> <ordinal> <name>  rename an existing parameter by index
//     proto <hexaddr> <name@loc> ...    commit a signature with custom storage;
//                                        loc = stack "off:size" (e.g. dst@4:4) or a
//                                        register "A0"/"D0" (e.g. count@D0). void return.
//     local <fnaddr> <old> <new>        rename a decompiler variable of that function
//                                        (local_10, iVar1, param_2, ...); commits it to the DB
//     pre   <hexaddr> <comment ...>     comment ABOVE the instruction at that address; the
//                                        decompiler prints it above the statement it feeds
//     sig   <fnaddr> <custom|dynamic> <convention> <ret storage> <ret type>
//     arg   <fnaddr> <ordinal> <storage> <name> <type>
//     lvar  <fnaddr> <storage>[@<first use>] <name> <type>
//                                        a function's committed signature, parameters and locals,
//                                        written by DumpLocals (dump_locals.sh); replayed into the
//                                        database as they are, so they survive a fresh import
//     nofn  <hexaddr> <why ...>         remove the function auto-analysis started at that address and clear
//                                        its listing (a phantom over data, e.g. a string disassembled into a
//                                        real entry point); applied before every other directive
//     code  <hexaddr> <fnaddr> [<from>] disassemble code reached only through a computed jump (a switch's
//                                        jump table, a pushed address + rts) and add it to the body of the
//                                        function at fnaddr; <from>, when given, is the computed jump, which
//                                        gets a COMPUTED_JUMP reference to the code. Applied after the fn lines
//
// sig/arg/lvar are the durable form of a function's variables: `local` (below) and `param` match
// one decompile's temp names, which a fresh import does not reproduce, because the decompiler
// splits and merges variables around what the database already holds. They are applied after
// every other directive and before `local`, which then finds its names already present.
//
// `local` names come from one decompile of the function, so register temps (iVar1) are
// matched by the numbering in the CURRENT decomp.c. Committing a rename can renumber the
// function's remaining temps on the next export: add all of a function's `local` lines from
// the same decomp.c, then re-read before adding more. A name already gone (applied on an
// earlier run -- its new name is present) is skipped, even if a renumbered temp now carries the
// old name; one never seen is reported, and a clash is reported instead of aborting the script.
//
// Use `proto` when Ghidra shows param_1/param_2 in the decompiler but never committed
// them (so `param` finds none) — e.g. stack-arg glue like the blit helpers. `param`
// only renames already-committed params (no storage change).
//
// `param` only renames a parameter Ghidra already recovered (no storage/convention
// change) — safe. For register-glue functions with no recovered params, document the
// register->role map in a `cmt` instead.
//
// fn/var may carry a trailing confidence tag comment, e.g.
//     fn 0x152ac draw_car           # confirmed by reading the body
//     fn 0x15872 draw_crash_fx      # ctx  (named from call-context, refinable)
// Everything from the first '#' on an fn/var line is ignored.
//
//@category Atari.ST
//@menupath Tools.Atari.Apply name map
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.cmd.disassemble.DisassembleCommand;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.AddressSet;
import ghidra.program.model.address.AddressSetView;
import ghidra.program.model.symbol.RefType;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.DataType;
import ghidra.program.model.data.DataTypeManager;
import ghidra.program.model.data.Undefined1DataType;
import ghidra.program.model.data.Undefined2DataType;
import ghidra.program.model.data.Undefined4DataType;
import ghidra.program.model.data.VoidDataType;
import ghidra.program.model.lang.Register;
import ghidra.program.model.listing.Data;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.LocalVariableImpl;
import ghidra.program.model.listing.Parameter;
import ghidra.program.model.listing.ParameterImpl;
import ghidra.program.model.listing.ReturnParameterImpl;
import ghidra.program.model.listing.Variable;
import ghidra.program.model.listing.VariableStorage;
import ghidra.program.model.pcode.HighFunction;
import ghidra.program.model.pcode.HighFunctionDBUtil;
import ghidra.program.model.pcode.HighSymbol;
import ghidra.program.model.symbol.SourceType;
import ghidra.util.data.DataTypeParser;
import ghidra.util.exception.DuplicateNameException;
import java.io.BufferedReader;
import java.io.FileReader;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;

public class ApplyNames extends GhidraScript {
    /** The longest 68000 instruction: an opcode word and two 32-bit extensions (move.l #imm,abs.l). */
    private static final int MAX_INSTRUCTION_BYTES = 10;

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        if (args.length == 0) {
            println("ApplyNames: need a map file path as the first argument");
            return;
        }
        int fns = 0;
        int vars = 0;
        int cmts = 0;
        int prms = 0;
        int prots = 0;
        int pres = 0;
        // fn address -> (old name -> new name); applied after the pass, one decompile per function
        Map<Address, Map<String, String>> locals = new LinkedHashMap<>();
        // fn address -> its sig / arg / lvar lines (fields after the address), replayed after the pass
        Map<Address, String[]> sigs = new LinkedHashMap<>();
        Map<Address, Map<Integer, String[]>> argLines = new LinkedHashMap<>();
        Map<Address, List<String[]>> lvars = new LinkedHashMap<>();
        List<String> lines = new ArrayList<>();
        try (BufferedReader r = new BufferedReader(new FileReader(args[0]))) {
            String l;
            while ((l = r.readLine()) != null) {
                lines.add(l.trim());
            }
        }
        int nofns = 0;
        for (String line : lines) {
            String[] parts = line.split("\\s+", 3);
            if (parts[0].equals("nofn") && parts.length >= 2) {
                nofns += removePhantom(hexAddr(parts[1])) ? 1 : 0;
            }
        }
        List<String[]> codes = new ArrayList<>();
        for (String line : lines) {
            if (line.isEmpty() || line.startsWith("#")) {
                continue;
            }
            String[] parts = line.split("\\s+", 3);
            if (parts.length < 3) {
                continue;
            }
            Address addr = hexAddr(parts[1]);
            // fn/var take a single name token; strip any trailing "# tag" comment.
            String name = parts[2].split("#", 2)[0].trim().split("\\s+")[0];
            switch (parts[0]) {
                case "fn":
                    Function func = getFunctionAt(addr);
                    if (func == null) {
                        // Auto-analysis sometimes lays a bogus data item (typically a
                        // 4-byte pointer guessed from a zero-padding hole) across a real
                        // entry point; disassemble() is then a no-op and createFunction
                        // fails. An `fn` directive asserts this address is code, so drop
                        // whatever data covers it first.
                        Data stale = getDataContaining(addr);
                        if (stale != null && stale.isDefined()) {
                            clearListing(stale.getMinAddress(), stale.getMaxAddress());
                        }
                        disassemble(addr);   // handlers reached only via jump tables
                        func = createFunction(addr, name);
                    }
                    if (func != null) {
                        func.setName(name, SourceType.USER_DEFINED);
                        fns++;
                    }
                    break;
                case "code":
                    codes.add(parts);
                    break;
                case "var":
                    createLabel(addr, name, true, SourceType.USER_DEFINED);
                    vars++;
                    break;
                case "cmt":
                    setPlateComment(addr, parts[2]);
                    cmts++;
                    break;
                case "pre":
                    setPreComment(addr, parts[2]);
                    pres++;
                    break;
                case "local": {
                    String[] on = parts[2].split("#", 2)[0].trim().split("\\s+");
                    if (on.length == 2) {
                        locals.computeIfAbsent(addr, a -> new LinkedHashMap<>()).put(on[0], on[1]);
                    }
                    break;
                }
                case "sig":
                    sigs.put(addr, parts[2].trim().split("\\s+", 4));
                    break;
                case "arg": {
                    String[] a = parts[2].trim().split("\\s+", 4);
                    argLines.computeIfAbsent(addr, k -> new TreeMap<>()).put(Integer.parseInt(a[0]), a);
                    break;
                }
                case "lvar":
                    lvars.computeIfAbsent(addr, k -> new ArrayList<>()).add(parts[2].trim().split("\\s+", 3));
                    break;
                case "param": {
                    Function pf = getFunctionAt(addr);
                    String[] pv = parts[2].trim().split("\\s+", 2);
                    if (pf != null && pv.length == 2) {
                        int ord = Integer.parseInt(pv[0]);
                        Parameter[] ps = pf.getParameters();
                        if (ord >= 0 && ord < ps.length) {
                            ps[ord].setName(pv[1].split("#", 2)[0].trim(),
                                    SourceType.USER_DEFINED);
                            prms++;
                        }
                    }
                    break;
                }
                case "proto": {
                    Function pf = getFunctionAt(addr);
                    if (pf != null) {
                        List<Variable> ps = new ArrayList<>();
                        for (String spec : parts[2].trim().split("\\s+")) {
                            if (spec.startsWith("#")) {
                                break;                       // trailing comment
                            }
                            String[] nl = spec.split("@", 2);
                            if (nl.length != 2) {
                                continue;
                            }
                            VariableStorage vs;
                            DataType dt;
                            if (nl[1].contains(":")) {       // stack: off:size
                                String[] os = nl[1].split(":");
                                int sz = Integer.parseInt(os[1]);
                                vs = new VariableStorage(currentProgram,
                                        Integer.parseInt(os[0]), sz);
                                dt = undef(sz);
                            } else {                         // register: A0/D0/...
                                Register reg = currentProgram.getRegister(nl[1]);
                                vs = new VariableStorage(currentProgram, reg);
                                dt = undef(reg.getMinimumByteSize());
                            }
                            ps.add(new ParameterImpl(nl[0], dt, vs, currentProgram));
                        }
                        pf.updateFunction(null,
                                new ReturnParameterImpl(VoidDataType.dataType, currentProgram),
                                ps, Function.FunctionUpdateType.CUSTOM_STORAGE, true,
                                SourceType.USER_DEFINED);
                        prots++;
                    }
                    break;
                }
                default:
                    break;
            }
        }
        int codeCount = 0;
        for (String[] c : codes) {
            Address at = hexAddr(c[1]);
            codeCount += addCode(at, c[2].split("#", 2)[0].trim().split("\\s+")) ? 1 : 0;
        }
        int sigCount = 0;
        for (Map.Entry<Address, String[]> e : sigs.entrySet()) {
            sigCount += applySignature(e.getKey(), e.getValue(), argLines.getOrDefault(e.getKey(), Map.of())) ? 1 : 0;
        }
        int lvarCount = 0;
        for (Map.Entry<Address, List<String[]>> e : lvars.entrySet()) {
            lvarCount += applyVariables(e.getKey(), e.getValue());
        }
        int lcls = applyLocals(locals);
        println(String.format("removed %d phantom functions, %d code blocks in their functions", nofns, codeCount));
        println(String.format("applied %d functions, %d vars, %d comments, %d pre-comments, %d params, %d protos, %d sigs, "
                + "%d lvars, %d locals", fns, vars, cmts, pres, prms, prots, sigCount, lvarCount, lcls));
    }

    /** A names.txt address field, "0x1e3d2" or "1e3d2". */
    private Address hexAddr(String field) {
        return toAddr(Long.parseLong(field.replace("0x", ""), 16));
    }

    /** The part of a set that no function other than keep (null: none) has in its body. */
    private AddressSet unowned(AddressSetView set, Function keep) {
        AddressSet free = new AddressSet(set);
        for (Iterator<Function> it = currentProgram.getFunctionManager().getFunctionsOverlapping(set); it.hasNext();) {
            Function other = it.next();
            if (!other.equals(keep)) {
                free.delete(other.getBody());
            }
        }
        return free;
    }

    /**
     * `nofn`: removes the function at addr and clears the instructions it covered that no other function owns (a
     * real function the phantom ran into keeps its code); false if no function is there.
     */
    private boolean removePhantom(Address addr) throws Exception {
        Function f = getFunctionAt(addr);
        if (f == null) {
            return false;
        }
        AddressSetView body = f.getBody();
        removeFunction(f);
        clearListing(unowned(body, null));
        return true;
    }

    /**
     * `code`: disassembles from addr and adds what that reaches (up to code already disassembled) to the body of
     * the function at fields[0]; fields[1], if present, is the computed jump to reference it from. A subroutine the
     * block calls that was not code yet becomes a function of its own rather than part of this body. False, with a
     * message, when the block cannot be made part of the function (already another function's code, say).
     */
    private boolean addCode(Address addr, String[] fields) throws Exception {
        Function f = getFunctionAt(hexAddr(fields[0]));
        if (f == null) {
            println("code: no function at " + fields[0]);
            return false;
        }
        if (getInstructionAt(addr) == null) {
            DisassembleCommand cmd = new DisassembleCommand(addr, null, true);
            cmd.applyTo(currentProgram, monitor);
            if (cmd.getDisassembledAddressSet().isEmpty()) {
                // Data typed under the first instruction makes the disassembler refuse it ("conflicting data"): a
                // long auto-analysis read as a pointer because its bytes look like an image address. Clear what
                // overlaps the instruction's longest span, say so, and try once more.
                Address spanEnd = addr.add(MAX_INSTRUCTION_BYTES - 1);
                for (Address at = addr; at.compareTo(spanEnd) <= 0; at = at.next()) {
                    Data stale = getDataContaining(at);
                    if (stale != null && stale.isDefined()) {
                        println("code: " + addr + ": cleared " + stale.getDataType().getName() + " at " + stale.getMinAddress());
                        clearListing(stale.getMinAddress(), stale.getMaxAddress());
                    }
                }
                cmd = new DisassembleCommand(addr, null, true);
                cmd.applyTo(currentProgram, monitor);
            }
            AddressSetView added = cmd.getDisassembledAddressSet();
            for (Instruction insn : currentProgram.getListing().getInstructions(added, true)) {
                if (insn.getFlowType().isCall()) {
                    for (Address target : insn.getFlows()) {
                        if (added.contains(target) && getFunctionAt(target) == null) {
                            createFunction(target, null);
                        }
                    }
                }
            }
            f.setBody(f.getBody().union(unowned(added, f)));
        }
        if (fields.length > 1 && !fields[1].isEmpty()) {
            Address from = hexAddr(fields[1]);
            currentProgram.getReferenceManager().addMemoryReference(from, addr, RefType.COMPUTED_JUMP, SourceType.USER_DEFINED, 0);
        }
        if (!f.getBody().contains(addr)) {
            Function owner = getFunctionContaining(addr);
            println("code: " + addr + " is not in " + f.getName() + (getInstructionAt(addr) == null ? " (not disassembled)"
                    : owner != null ? " (it belongs to " + owner.getName() + ")" : " (code outside any function: clear it first)"));
            return false;
        }
        return true;
    }

    /** `sig` + its `arg` lines: commits the signature with the dumped storage, types and names. */
    private boolean applySignature(Address fnAddr, String[] sig, Map<Integer, String[]> argLines) {
        Function f = getFunctionAt(fnAddr);
        if (f == null || sig.length < 4) {
            println("sig: no function at " + fnAddr);
            return false;
        }
        try {
            boolean custom = sig[0].equals("custom");
            List<Variable> params = new ArrayList<>();
            for (String[] a : argLines.values()) {               // ordinal order (TreeMap)
                params.add(new ParameterImpl(a[2], dataType(a[3]), storage(a[1]), currentProgram));
            }
            ReturnParameterImpl ret = new ReturnParameterImpl(dataType(sig[3]), storage(sig[2]), currentProgram);
            f.updateFunction(sig[1], ret, params,
                    custom ? Function.FunctionUpdateType.CUSTOM_STORAGE : Function.FunctionUpdateType.DYNAMIC_STORAGE_ALL_PARAMS,
                    true, SourceType.USER_DEFINED);
            return true;
        } catch (Exception ex) {
            println("sig: " + f.getName() + ": " + ex.getMessage());
            return false;
        }
    }

    /**
     * The `lvar` lines of one function: a local already at that storage and first use is renamed and
     * retyped, any other is added. Returns the count applied; a failure is reported, not thrown.
     */
    private int applyVariables(Address fnAddr, List<String[]> lines) {
        Function f = getFunctionAt(fnAddr);
        if (f == null) {
            println("lvar: no function at " + fnAddr);
            return 0;
        }
        int applied = 0;
        for (String[] l : lines) {
            try {
                int at = l[0].lastIndexOf('@');
                VariableStorage vs = storage(at < 0 ? l[0] : l[0].substring(0, at));
                int firstUse = at < 0 ? 0 : Integer.parseInt(l[0].substring(at + 1));
                DataType dt = dataType(l[2]);
                Variable existing = null;
                for (Variable v : f.getLocalVariables()) {
                    if (v.getVariableStorage().equals(vs) && v.getFirstUseOffset() == firstUse) {
                        existing = v;
                    }
                }
                if (existing == null) {
                    f.addLocalVariable(new LocalVariableImpl(l[1], firstUse, dt, vs, currentProgram), SourceType.USER_DEFINED);
                } else {
                    existing.setDataType(dt, SourceType.USER_DEFINED);
                    existing.setName(l[1], SourceType.USER_DEFINED);
                }
                applied++;
            } catch (Exception ex) {
                println("lvar: " + f.getName() + ": " + l[1] + " at " + l[0] + ": " + ex.getMessage());
            }
        }
        return applied;
    }

    private VariableStorage storage(String serialized) throws Exception {
        return VariableStorage.deserialize(currentProgram, serialized);
    }

    /** A dumped data type path (`/short *`): the program's own type, else parsed, else undefined of that size. */
    private DataType dataType(String path) throws Exception {
        DataTypeManager dtm = currentProgram.getDataTypeManager();
        DataType dt = dtm.getDataType(path);
        if (dt == null) {
            dt = new DataTypeParser(dtm, dtm, null, DataTypeParser.AllowedDataTypes.ALL).parse(path.substring(1));
        }
        return dt;
    }

    /** Renames decompiler variables, decompiling each function once; returns the count renamed. */
    private int applyLocals(Map<Address, Map<String, String>> locals) throws Exception {
        if (locals.isEmpty()) {
            return 0;
        }
        DecompInterface ifc = new DecompInterface();
        ifc.openProgram(currentProgram);
        int renamed = 0;
        try {
            for (Map.Entry<Address, Map<String, String>> e : locals.entrySet()) {
                Function f = getFunctionAt(e.getKey());
                if (f == null) {
                    println("local: no function at " + e.getKey());
                    continue;
                }
                DecompileResults res = ifc.decompileFunction(f, 60, monitor);
                HighFunction hf = res == null ? null : res.getHighFunction();
                if (hf == null) {
                    println("local: decompile failed for " + f.getName());
                    continue;
                }
                Map<String, String> todo = new LinkedHashMap<>(e.getValue());
                List<HighSymbol> syms = new ArrayList<>();
                for (Iterator<HighSymbol> it = hf.getLocalSymbolMap().getSymbols(); it.hasNext();) {
                    syms.add(it.next());
                }
                // A new name already present was applied on an earlier run. Its old name may since have
                // passed to another temp (renumbering), so it must not be renamed again.
                todo.values().removeIf(nn -> syms.stream().anyMatch(s -> s.getName().equals(nn)));
                for (HighSymbol sym : syms) {
                    String nn = todo.remove(sym.getName());
                    if (nn == null) {
                        continue;
                    }
                    try {
                        HighFunctionDBUtil.updateDBVariable(sym, nn, null, SourceType.USER_DEFINED);
                        renamed++;
                    } catch (DuplicateNameException ex) {
                        println("local: " + f.getName() + ": " + nn + " clashes with another symbol");
                    } catch (RuntimeException ex) {
                        // e.g. a symbol the decompiler keeps in its map with no variable behind it
                        println("local: " + f.getName() + ": cannot rename " + sym.getName() + " (" + ex.getMessage() + ")");
                    }
                }
                for (String missing : todo.keySet()) {
                    println("local: " + f.getName() + " has no variable " + missing);
                }
            }
        } finally {
            ifc.dispose();
        }
        return renamed;
    }

    private static DataType undef(int size) {
        if (size == 1) {
            return Undefined1DataType.dataType;
        }
        if (size == 2) {
            return Undefined2DataType.dataType;
        }
        return Undefined4DataType.dataType;
    }
}