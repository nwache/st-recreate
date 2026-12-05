// Exports the program's executable block as a 68000 assembly listing with the names applied: the listing a
// reconstruction is read from. Every instruction is printed with its address, its bytes and Ghidra's operand
// text, so calls and branches read as their names.txt labels; a memory reference the operand text leaves as
// a displacement -- an n(a4) global -- gets its name as a trailing comment (from Ghidra's reference, else
// computed from the a4 value the project pinned with SetRegisterValue.java). A function opens with a rule, its
// name and its plate comment; a pre-comment precedes its statement. A run of bytes that are not instructions
// (data, tables, padding) collapses into one line naming its span, with any labels inside it listed.
//
// Unlike a linear sweep, this follows Ghidra's analysis: an instruction is printed only where the disassembler
// put one, so data inside code never desynchronises the decode.
//
// Headless post-script; the output path is the first script arg (default ./listing.asm).
//
//@category Atari.ST
//@menupath Tools.Atari.Export assembly listing
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.CodeUnit;
import ghidra.program.model.listing.CodeUnitFormat;
import ghidra.program.model.listing.CodeUnitFormatOptions;
import ghidra.program.model.listing.CodeUnitIterator;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Instruction;
import ghidra.program.model.listing.Listing;
import ghidra.program.model.mem.MemoryAccessException;
import ghidra.program.model.mem.MemoryBlock;
import ghidra.program.model.symbol.Reference;
import ghidra.program.model.symbol.Symbol;
import ghidra.program.model.lang.Register;
import ghidra.program.model.lang.RegisterValue;
import java.io.PrintWriter;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

public class ExportListing extends GhidraScript {

    static final int BYTES_COLUMN = 22;          // wide enough for a 10-byte instruction in hex
    static final String RULE = "; " + "-".repeat(100);

    static final Pattern A4_OPERAND = Pattern.compile("\\((-?)0x([0-9a-f]+),A4\\)");

    private PrintWriter out;
    private Address runStart;                    // first address of the pending run of non-instruction bytes
    private Address runEnd;
    private final StringBuilder runLabels = new StringBuilder();

    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        String outPath = args.length > 0 ? args[0] : "listing.asm";
        Listing listing = currentProgram.getListing();
        CodeUnitFormat format = new CodeUnitFormat(CodeUnitFormatOptions.ShowBlockName.NEVER,
                CodeUnitFormatOptions.ShowNamespace.NEVER);
        int instructions = 0;
        try (PrintWriter w = new PrintWriter(outPath)) {
            out = w;
            w.println("; Assembly listing of " + currentProgram.getName() + " (Ghidra addresses, names applied)");
            for (MemoryBlock block : currentProgram.getMemory().getBlocks()) {
                if (!block.isExecute() || !block.isInitialized()) {
                    continue;
                }
                w.println("; block " + block.getName() + " " + block.getStart() + ".." + block.getEnd());
                CodeUnitIterator units = listing.getCodeUnits(block.getStart(), true);
                while (units.hasNext() && !monitor.isCancelled()) {
                    CodeUnit unit = units.next();
                    if (!block.contains(unit.getAddress())) {
                        break;
                    }
                    if (!(unit instanceof Instruction)) {
                        extendRun(unit);
                        continue;
                    }
                    flushRun();
                    printHeader(unit);
                    String text = format.getRepresentationString(unit);
                    w.printf("%06x: %-" + BYTES_COLUMN + "s %s%s%n", unit.getAddress().getOffset(), hex(unit), text,
                            referenceNames(unit, text));
                    instructions++;
                }
                flushRun();
            }
        }
        println("exported " + instructions + " instructions -> " + outPath);
    }

    /** the function rule and plate comment, the label and the pre-comment due before an instruction */
    private void printHeader(CodeUnit unit) {
        Address at = unit.getAddress();
        Function function = getFunctionAt(at);
        if (function != null) {
            out.println(RULE);
            out.println("; " + function.getName() + " @ " + at);
            printComment(function.getComment());
        }
        Symbol symbol = getSymbolAt(at);
        if (symbol != null && (function == null || !symbol.getName().equals(function.getName()))) {
            out.println(symbol.getName() + ":");
        }
        printComment(unit.getComment(CodeUnit.PRE_COMMENT));
    }

    /** "  ; name, ..." for the memory references the operand text does not already name ("" if none) */
    private String referenceNames(CodeUnit unit, String text) {
        StringBuilder names = new StringBuilder();
        for (Reference reference : unit.getReferencesFrom()) {
            if (!reference.isMemoryReference() || reference.getReferenceType().isFlow()) {
                continue;
            }
            Symbol symbol = getSymbolAt(reference.getToAddress());
            String name = symbol != null ? symbol.getName() : reference.getToAddress().toString();
            addName(names, text, name);
        }
        Long a4 = pinnedA4(unit.getAddress());
        Matcher operand = A4_OPERAND.matcher(text);
        while (a4 != null && operand.find()) {               // no reference recorded (lea, pea): compute it
            long displacement = Long.parseLong(operand.group(2), 16) * (operand.group(1).isEmpty() ? 1 : -1);
            Symbol symbol = getSymbolAt(toAddr(a4 + displacement));
            addName(names, text, symbol != null ? symbol.getName() : String.format("$%x", a4 + displacement));
        }
        return names.toString();
    }

    private static void addName(StringBuilder names, String text, String name) {
        if (!text.contains(name) && names.indexOf(name) < 0) {
            names.append(names.length() == 0 ? "  ; " : ", ").append(name);
        }
    }

    /** the A4 value pinned at this address (small-model C's data base), or null where none is */
    private Long pinnedA4(Address at) {
        Register a4 = currentProgram.getRegister("A4");
        RegisterValue value = a4 == null ? null : currentProgram.getProgramContext().getRegisterValue(a4, at);
        return value == null || !value.hasValue() ? null : value.getUnsignedValue().longValue();
    }

    private void printComment(String comment) {
        if (comment == null) {
            return;
        }
        for (String line : comment.split("\n")) {
            out.println(";   " + line);
        }
    }

    private void extendRun(CodeUnit unit) {
        if (runStart == null) {
            runStart = unit.getAddress();
        }
        runEnd = unit.getMaxAddress();
        Symbol symbol = getSymbolAt(unit.getAddress());
        if (symbol != null && !symbol.isDynamic()) {
            runLabels.append(runLabels.length() == 0 ? "" : ", ").append(symbol.getName());
        }
    }

    private void flushRun() {
        if (runStart == null) {
            return;
        }
        long length = runEnd.subtract(runStart) + 1;
        out.printf("%06x: ; %d bytes, not code, to %06x%s%n", runStart.getOffset(), length, runEnd.getOffset(),
                runLabels.length() == 0 ? "" : " (labels: " + runLabels + ")");
        runStart = null;
        runLabels.setLength(0);
    }

    private static String hex(CodeUnit unit) {
        try {
            StringBuilder text = new StringBuilder();
            for (byte b : unit.getBytes()) {
                text.append(String.format("%02x", b & 0xff));
            }
            return text.toString();
        } catch (MemoryAccessException e) {
            return "??";
        }
    }
}
