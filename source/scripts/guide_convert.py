#!/usr/bin/env python3
# *******************************************************************************************
# *******************************************************************************************
#
#       Name :      guide_convert.py
#       Purpose :   Turn the Mindset Software Developer's Guide's text (the OCR layer of the
#                   scanned PDF, as pdftotext -layout gives it) into a clean, flowing PDF
#                   (or Markdown).
#       Date :      15th December 2026
#       Author :    Paul Robson (paul@robsons.org.uk)
#
# *******************************************************************************************
# *******************************************************************************************
#
#       python3 source/scripts/guide_convert.py downloads/docs/Mindset_Software_Developers_Guide.txt \
#                                        documents/developers-guide.pdf
#
#       (A target ending .md writes the Markdown instead : the PDF is made from it. The PDF
#       needs reportlab, and pdftoppm for the figures, which are cut from the scanned PDF :
#       the text file's name with .pdf, or a third argument.)
#
#       What it does, page by page and then line by line :
#
#       -   keeps only the body (pages 10-243) : the contents, lists of figures and tables,
#           and the index (which gives printed page numbers, no longer there) are dropped,
#           and a contents list is made from the headings instead ;
#       -   drops each page's number (1-4, 4-28 ...) at its foot ;
#       -   drops the text the OCR found in the figures (the line ranges are listed below,
#           found by hand), and puts in their place the pictures, cut from the scan ;
#       -   joins lines into paragraphs (joining words split by a hyphen at a line's end),
#           and joins paragraphs split by a page break ;
#       -   makes headings (Section n, CAPITALS, Title Case lines, and the command headings
#           "NAME -- Int. EFH, (AH) = nnH"), in mixed case ;
#       -   makes the command layouts ("Function:", "Description:", "Input Parameters:" ...)
#           bold labels, register entries ("(AL) is ...") a list, and bullets a list ;
#       -   keeps tables (blocks whose lines are in columns) as they are, in a fixed width
#           block ;
#       -   puts right some of the OCR's usual mistakes (the list is below).
#
#       Not everything the OCR got wrong is found : where the text matters, check the PDF.
#
# *******************************************************************************************
# *******************************************************************************************

import os
import re
import sys

FIRST_PAGE = 10                                                                     # The body : pages
LAST_PAGE = 243                                                                     # 10 to 243 of the PDF.

#
#       The figures : PDF page : (first line, last line) of the OCR's text from the picture,
#       counted from 0 in the page (as pdftotext -layout gives it), the caption, and where
#       the picture is on the scanned page, in points from its top left (x0, y0, x1, y1 ;
#       from the OCR's line positions, pdftotext -bbox-layout), to be cut out of the scan
#       and put in the PDF.
#
FIGURES = {
    13:  (0, 90, "Figure 1-1: System block diagram", (40, 58, 572, 647)),
    75:  (22, 53, "Figure 4-1: Definition of bits within a color palette entry", (68, 326, 548, 496)),
    77:  (10, 26, "Figure 4-2: Screen layout of the Mindset Personal Computer", (60, 180, 552, 388)),
    108: (4, 67, "Figure 4-3: Operation of the BLT COPY command", (74, 132, 546, 645)),
    132: (9, 46, "Figure 4-4: Operation of BLT FILLED ELLIPSES command", (100, 196, 504, 500)),
    166: (12, 28, "Figure 6-1: Mindset Keyboard", (100, 232, 448, 488)),
    167: (12, 32, "Figure 6-2: System configuration screen", (140, 242, 470, 568)),
    214: (13, 32, "Figure 10-1: Cursor shape definition", (148, 242, 492, 462)),
}
FIGURE_DPI = 200                                                                    # The pictures' resolution.

#
#       Headings in capitals are put in mixed case ; these words stay in capitals.
#
ACRONYMS = {"CPU", "RAM", "ROM", "BIOS", "GCP", "I/O", "IO", "RS", "CSP", "AM", "FM", "ASCII", "TV", "RGB",
            "VBLANK", "DOS", "IBM", "BLT", "BLTS", "DMA", "CRT", "PC", "RT", "ID", "DTR", "DSR", "CTS", "RTS",
            "LED", "PAL", "NTSC", "EEH", "EFH", "AH", "AL", "INT", "FCB", "FAT", "UART", "XON", "XOFF", "CR",
            "LF", "D/A", "A/D", "II", "III", "IV"}
SMALL_WORDS = {"a", "an", "and", "the", "of", "to", "in", "on", "for", "with", "or", "by", "as", "at", "from",
               "into", "per", "vs"}

#
#       The OCR's mistakes put right : (pattern, replacement), as regular expressions, in
#       order. Only ones that are sure are here.
#
FIXES = [
    (r"\b1/0\b", "I/O"),
    (r"\bCOpy\b", "COPY"),
    (r"\bCo11ision", "Collision"),
    (r"\bCo1Iision", "Collision"),
    (r"\bC1ip\b", "Clip"),
    (r"\bDRs\b", "ORs"),
    (r"\bexclusive-DRs\b", "exclusive-ORs"),
    (r"\bMIHDSET-HATIVE\b", "MINDSET-NATIVE"),
    (r"\bReM BIOS\b", "ROM BIOS"),
    (r"\bCOBFIG\b", "CONFIG"),
    (r"\bCC»tPATIBILITY\b", "COMPATIBILITY"),
    (r"\bNOM LOCK\b", "NUM LOCK"),
    (r"\btqe\b", "the"),
    (r"\boursor\b", "cursor"),
    (r"\bcommano\b", "command"),
    (r"\bSyste~\s+", "System "),
    (r"\bCU~SOR\b", "CURSOR"),
    (r"\besp Register\b", "CSP Register"),
    (r"\bi8\b", "18"),
    (r"\bKeyboardlGCP\b", "Keyboard/GCP"),
    (r"\ba-bit\b", "8-bit"),
    (r"\bser-vice\b", "service"),
    (r"\bin'the\b", "in the"),
    (r"\bor,disable\b", "or disable"),
    (r"\beither'\s", "either "),
    (r"compatible\.\s+with", "compatible with"),
    (r"\bexternal\.(\s+video)", r"external\1"),
    (r"\bCUST<If SOURD-", "CUSTOM SOUND-"),
    (r"\bIIO DEVICES\b", "I/O DEVICES"),
    (r"\bI10\b", "I/O"),
    (r"^Disk IIO ~ Interrupt 138$", "Disk I/O -- Interrupt 13H"),
    (r"^Keyboard Break\s+Interrupt lBB$", "Keyboard Break -- Interrupt 1BH"),
    (r"·", " "),
    (r"\s+•\s*\.?(?=\s|$)", "."),
    (r"\bReg'ister\b", "Register"),
    (r"\b(Register|slot) 11([12])\b", r"\1 #\2"),
    (r"\baO-column\b", "80-column"),
    (r"\band a pages\b", "and 8 pages"),
    (r"\b(\d+)BK\b", r"\g<1>8K"),
    (r"\b[hm]ihdset\b", "mindset"),
    (r"\b[HM]IHDSET\b", "MINDSET"),
    (r"\bMOde\b", "Mode"),
    (r"\bj\.nterlaced\b", "interlaced"),
    (r"\bMiridset\b", "Mindset"),
    (r"\bcqhhands\b", "commands"),
    (r"\bproQessor\b", "processor"),
    (r"\bc1ip\b", "clip"),
    (r"\bIrlterrupt\b", "Interrupt"),
    (r"\bspe[oq]ify\b", "specify"),
    (r"\bBurrered\b", "Buffered"),
    (r"\bErrects\b", "Effects"),
    (r"\bHUsic\b", "Music"),
    (r"\beOPY\b", "COPY"),
    (r"\bregiste~s\b", "registers"),
    (r"\brema~n~ng\b", "remaining"),
    (r"\bm1x1ng\b", "mixing"),
    (r"\bdperation\b", "operation"),
    (r"\bjoystickl\b", "joystick/"),
    (r"\bdigita'l\b", "digital"),
    (r"\br'eal\b", "real"),
    (r"\breplace'the\b", "replace the"),
    (r"(\w)~(\w)", r"\1 \2"),                                                       # A speck between words,
    (r"(\w)~(?=[\s.,;:)]|$)", r"\1"),                                                # or after one.                                                   # A speck read as a bullet.
    (r"\bHODE\b", "MODE"),
    (r"\bComands\b", "Commands"),
    (r"\beART\b", "CART"),
    (r"\bMODUL~", "MODULE"),
    (r"\bTille of Day\b", "Time of Day"),
    (r"\bOOH\b", "00H"),
    (r"\b(?=[0-9A-FO]*[0-9A-F])([0-9A-FO]{1,5})H\b", lambda m: m.group(1).replace("O", "0") + "H"),
]

#
#       A command heading : "SET TRANSFER MODE -- Int. EFH, (AH) = 02H".
#
COMMAND = re.compile(r"^([A-Z][A-Za-z0-9 /,\-'&()~]+?)\s+--\s+Int\.?\s*([0-9A-FOlIBHaD]{2,3})\s*,?\s*\(A[HRB]\)\s*=\s*([0-9A-FOlIBHaD]{2,3})\b(.*)$")
INTERRUPT = re.compile(r"^([A-Z][A-Za-z /\-]+?)\s*[·]?\s*--\s*Interrupt\s*[·]?\s*([0-9A-FOlIBHaD]{2,3})\b(.*)$")
SECTION = re.compile(r"^(Section \d+|Appendix [A-Z])$")
PAGE_NUMBER = re.compile(r"^\s*([0-9A-Z]{1,2}-\s?[0-9lI]{1,2}|[ivx]+|\d{1,3})\s*[./•·,'`~]*\s*$")  # 4-28, A-l, 4-59 ./
LABEL = re.compile(r"^([A-Z][A-Za-z ]{2,20}):\s+(\S.*)$")                           # "Function:      text"
LABEL_ALONE = re.compile(r"^([A-Z][A-Za-z ]{2,20}):\s*$")
REGISTER = re.compile(r"^(\((?:[A-Z]{2}|[A-Z]{2}:\[?[A-Z]{2}\]?|ES:\[[A-Z]{2}\])\))\s+(\S.*)$")   # "(AL)  is ..."
BULLET = re.compile(r"^[•·]\s*(.*)$")
NUMBERED = re.compile(r"^(\d{1,2})\.\s+(.*)$")
LETTERED = re.compile(r"^([a-h])\.\s+(.*)$")                                        # "a.   The BLT ID ..."


def is_item(text):
    """A list item : a bullet, a number or a letter."""
    return BULLET.match(text) or NUMBERED.match(text) or LETTERED.match(text)
GAP = re.compile(r"\S\s{3,}\S")                                                     # Columns.
CAPTION = re.compile(r"^(Table|Figure)\s+(\d+)-\s*(\d+)\s*:\s*(.*)$")


def hex_of(text):
    """A two digit hex number from a command heading, the OCR's look-alikes put right
    (O and a for 0, l and I for 1) ; a third character is the H, however it was read
    (8, B and D are common)."""
    text = text.replace("O", "0").replace("a", "0").replace("l", "1").replace("I", "1")
    return text[:2] + "H"


def command_heading(text):
    """A command heading's text, put right, and what follows it on its line ; or None."""
    command = COMMAND.match(text)
    if command:
        return "%s -- Int. %s, (AH) = %s" % (command.group(1).strip(), hex_of(command.group(2)),
                                              hex_of(command.group(3))), command.group(4).strip()
    interrupt = INTERRUPT.match(text)
    if interrupt and len(interrupt.group(1).split()) <= 6:
        return "%s -- Interrupt %s" % (interrupt.group(1).strip(), hex_of(interrupt.group(2))), interrupt.group(3).strip()
    return None


def mixed_case(text):
    """A heading in capitals in mixed case ("THE CPU, RAM, AND ROM" : "The CPU, RAM, and ROM").
    Headings already in mixed case, numbers (00H, 8-bit) and acronyms are left."""
    section = re.match(r"^((?:Section \d+|Appendix [A-Z]): )(.*)$", text)          # "Section 1: INTRODUCTION"
    if section:
        return section.group(1) + mixed_case(section.group(2))
    letters = [c for c in text if c.isalpha()]
    if not letters or sum(c.isupper() for c in letters) < len(letters) * 0.8:
        return text                                                                 # (Already mixed.)

    def word_case(word, first):
        core = word.strip("()[],.:;\"'")
        if not core or not any(c.isalpha() for c in core) or any(c.isdigit() for c in core) \
                or core.upper() in ACRONYMS:
            return word                                                             # 00H, (AH), RS-232-C ...
        if "/" in core and core.upper() not in ACRONYMS:                            # ATTRIBUTE/CHARACTER
            return "/".join(word_case(part, first) for part in word.split("/"))
        if "-" in core:                                                             # MINDSET-NATIVE
            return "-".join(word_case(part, first and i == 0) for i, part in enumerate(word.split("-")))
        lower = word.lower()
        if not first and core.lower() in SMALL_WORDS:
            return lower
        at = next(i for i, c in enumerate(lower) if c.isalpha())
        return lower[:at] + lower[at].upper() + lower[at + 1:]

    words = text.split(" ")
    out = []
    for i, word in enumerate(words):
        first = i == 0 or (i > 0 and words[i - 1].endswith((":", "--")))            # After "Section 1:".
        out.append(word_case(word, first))
    return " ".join(out)


def fix(text):
    """The OCR's mistakes, put right."""
    for pattern, replacement in FIXES:
        text = re.sub(pattern, replacement, text)
    return text


def pages_of(text):
    """The body's pages, each a list of lines, with figures and page numbers taken out."""
    pages = text.split("\f")
    body = []
    for number in range(FIRST_PAGE, LAST_PAGE + 1):
        lines = pages[number - 1].split("\n")
        lines = [line.rstrip() for line in lines]
        if number in FIGURES:                                                       # The figure's text,
            first, last, caption, box = FIGURES[number]                             # for its caption.
            lines = lines[:first] + ["", "\x01" + caption, ""] + lines[last + 1:]
            lines = [line for line in lines if not CAPTION.match(line.strip()) or not line.strip().startswith("Figure")]
        while lines and (lines[-1].strip() == "" or                                 # The page number at
                         not re.search(r"[A-Za-z0-9]", lines[-1])):                 # the foot (and specks
            lines.pop()                                                             # after it).
        if lines and PAGE_NUMBER.match(lines[-1]):
            lines.pop()
        body.append(lines)
    return body


def join_pages(pages):
    """One list of lines. A page that ends mid sentence runs on into the next."""
    lines = []
    for page in pages:
        while lines and lines[-1].strip() == "":
            lines.pop()
        while page and page[0].strip() == "":
            page = page[1:]
        ends_sentence = not lines or re.search(r"[.:;?!)\"']$", lines[-1].strip()) is not None \
            or lines[-1].startswith("\x01") \
            or GAP.search(lines[-1].strip()) is not None \
            or (len(page) > 1 and page[1].strip() == "")                            # (A caption, a table's row,
                                                                                    # or a heading : a line on
                                                                                    # its own.)
        if ends_sentence or not page or page[0][:1] == " ":                         # (An indented line
            lines.append("")                                                        # starts something.)
        lines.extend(page)
    return lines


def blocks_of(lines):
    """Lines in blocks, split at blank lines."""
    blocks, block = [], []
    for line in lines:
        if line.strip() == "":
            if block:
                blocks.append(block)
            block = []
        else:
            block.append(line)
    if block:
        blocks.append(block)
    return blocks


def indent(line):
    return len(line) - len(line.lstrip())


def dictionary():
    """The system's word list, if it has one (to tell a word split at a line's end from a
    hyphenated one)."""
    for name in ("/usr/share/dict/words", "/usr/share/dict/american-english"):
        try:
            return {word.strip().lower() for word in open(name, errors="ignore")}
        except OSError:
            pass
    return set()


WORDS = dictionary()


def is_word(word):
    word = word.lower()
    return word in WORDS or (word.endswith("s") and word[:-1] in WORDS) or \
        (word.endswith("ed") and (word[:-2] in WORDS or word[:-1] in WORDS)) or \
        (word.endswith("ing") and word[:-3] in WORDS)


def unhyphen(before, after):
    """A hyphen at a line's end, between 'before' and 'after' : a word split in two (joined),
    or a word with a hyphen (kept) ?"""
    left = re.search(r"([A-Za-z]+)-$", before)
    right = re.match(r"([A-Za-z]+)", after)
    if left and right:
        joined, a, b = left.group(1) + right.group(1), left.group(1), right.group(1)
        if not is_word(joined) and is_word(a) and is_word(b) and len(a) > 2:
            return before + after                                                   # user-defined
    return before[:-1] + after                                                      # infor-mation


def join_lines(lines):
    """Lines into one paragraph : a word split by a hyphen at a line's end is joined (but a
    word with a hyphen keeps it)."""
    text = ""
    for line in lines:
        line = line.strip()
        if text.endswith("-") and line[:1].islower() and not text.endswith("--"):
            text = unhyphen(text, line)
        elif text:
            text += " " + line
        else:
            text = line
    return re.sub(r"\s{2,}", " ", text)


def is_table(block):
    """In columns : most of its lines have gaps of three spaces or more inside them."""
    if len(block) < 2:
        return False
    columned = sum(1 for line in block if GAP.search(line.strip()))
    return columned * 2 >= len(block)


def is_heading(block):
    """A single short line, without a full stop, that isn't a sentence."""
    if len(block) != 1:
        return False
    text = block[0].strip()
    if SECTION.match(text):
        return True
    if len(text) > 70 or text.endswith((".", ",", ";", ":")) or GAP.search(text):
        return False
    words = text.split()
    if len(words) > 10:
        return False
    if text.upper() == text and any(c.isalpha() for c in text):                     # CAPITALS.
        return True
    small = {"a", "an", "and", "the", "of", "to", "in", "on", "for", "with", "or", "by", "as", "from", "at"}
    return all(w[0].isupper() or w in small or not w[0].isalpha() for w in words)   # Title Case.


class Writer:
    """Builds the Markdown, and the contents list from its headings."""

    def __init__(self):
        self.out = []
        self.contents = []

    def paragraph(self, text):
        self.out.append(fix(text))
        self.out.append("")

    def heading(self, level, text):
        text = mixed_case(fix(text).lstrip(" .,'`"))
        anchor = re.sub(r"[^a-z0-9 -]", "", text.lower()).strip().replace(" ", "-")
        self.contents.append((level, text, anchor))
        self.out.append("#" * level + " " + text)
        self.out.append("")

    def table(self, block, caption=None):
        if caption:
            self.out.append("**" + fix(caption) + "**")
            self.out.append("")
        block = [table_line(line) for line in block]                                # Junk from rules taken
        block = [line for line in block if len(line.strip()) > 2]                   # out.
        if not block:
            return
        least = min(indent(line) for line in block)
        if not caption and len(self.out) >= 2 and self.out[-2] == "```" and self.out[-1] == "":
            self.out.pop()                                                          # Run on from the table
            self.out.pop()                                                          # just before (a blank
            self.out.append("")                                                     # line between).
        else:
            self.out.append("```")
        for line in block:
            self.out.append(fix(line[least:]))
        self.out.append("```")
        self.out.append("")


def table_line(line):
    """A table's line : the OCR's reading of ruled lines taken out, and addresses (five hex
    digits, mostly 0s, read as O's) put right."""
    line = re.sub(r"\s*[\.\-_~,:;|!']*[\.\-_~,:;|]{3,}[\.\-_~,:;|!'\s]*", "   ", line).rstrip()
    return re.sub(r"\b(?=[0-9A-FOl]*[O0]{3})[0-9A-FOl]{5}\b", lambda m: m.group(0).replace("O", "0").replace("l", "1"), line)


def convert_block(block, writer, state):
    """One block (lines between blank lines) into Markdown."""
    first = block[0].strip()

    if first.startswith("\x01"):                                                    # A figure's caption.
        writer.paragraph("*[" + first[1:] + " : a picture, in the PDF.]*")
        if block[1:]:
            convert_lines(block[1:], writer)
        return

    caption = CAPTION.match(first)                                                  # A table's caption : the
    if caption and caption.group(1) == "Table":                                     # table follows.
        state["caption"] = "Table %s-%s: %s" % (caption.group(2), caption.group(3), caption.group(4).strip())
        rest = block[1:]
        if rest:
            writer.table(rest, state.pop("caption"))
        return

    if state.get("caption"):                                                        # The table after its
        writer.table(block, state.pop("caption"))                                   # caption.
        return

    command = command_heading(fix(first))                                              # A command, and perhaps
    if command:                                                                     # its text after it.
        writer.heading(3, command[0])
        rest = ([" " * indent(block[0]) + command[1]] if command[1] else []) + block[1:]
        if rest:
            convert_lines(rest, writer)
        return

    if is_heading(block):
        if SECTION.match(first):
            state["section"] = first                                                # Joined to its title.
        elif state.get("section"):
            writer.heading(1, state.pop("section") + ": " + first)
        elif first.upper() == first:
            writer.heading(2, first)
        else:
            writer.heading(3, first)
        return

    convert_lines(block, writer)


def convert_lines(block, writer):
    """A block of text : labels, registers, bullets, numbered items, tables, paragraphs."""
    i = 0
    paragraph = []

    def flush():
        if paragraph:
            writer.paragraph(join_lines(paragraph))
            paragraph.clear()

    while i < len(block):
        line = block[i]
        text = line.strip().lstrip("'`")                                            # (Specks, read as quotes.)

        if text in ("Input", "Output") and i + 1 < len(block) and block[i + 1].strip().startswith("Parameters:"):
            flush()                                                                 # "Input / Parameters:"
            rest = block[i + 1].strip()[len("Parameters:"):].strip()
            writer.out.append("**%s parameters:**" % text)
            writer.out.append("")
            block = block[:i] + [" " * 15 + rest] + block[i + 2:] if rest else block[:i] + block[i + 2:]
            continue

        label = LABEL.match(text) if indent(line) < 4 else None
        alone = LABEL_ALONE.match(text) if indent(line) < 4 else None
        if label and not GAP.search(label.group(2)) or alone:
            flush()
            if alone:
                writer.out.append("**%s:**" % alone.group(1))
                writer.out.append("")
                i += 1
                continue
            writer.out.append("**%s:**" % label.group(1))                           # The label, then its text
            writer.out.append("")                                                   # as from the column it
            block = block[:i] + [" " * 15 + label.group(2)] + block[i + 1:]         # starts at.
            continue

        register = REGISTER.match(text)
        if register:
            flush()
            item = [register.group(2)]
            i += 1
            while i < len(block) and not REGISTER.match(block[i].strip().lstrip("'`")) \
                    and not GAP.search(block[i].strip()) and not is_item(block[i].strip()):
                item.append(block[i])
                i += 1
            writer.out.append("- **%s** %s" % (register.group(1), fix(join_lines(item))))
            if i >= len(block) or not REGISTER.match(block[i].strip()):
                writer.out.append("")
            continue

        bullet = BULLET.match(text)
        number = NUMBERED.match(text)
        letter = LETTERED.match(text)
        if bullet or number or letter:
            flush()
            item = [bullet.group(1) if bullet else (number or letter).group(2)]
            i += 1
            while i < len(block) and not is_item(block[i].strip()) and not REGISTER.match(block[i].strip()):
                item.append(block[i])
                i += 1
            mark = "-" if bullet else (number.group(1) + "." if number else "   - " + letter.group(1) + ".")
            writer.out.append("%s %s" % (mark, fix(join_lines(item))))
            if i >= len(block):
                writer.out.append("")
            continue

        if text.startswith("None.") and len(block) == i + 1:                        # "None.   All registers
            paragraph.append(re.sub(r"\s{2,}", " ", text))                          # remain unchanged."
            i += 1
            continue

        if GAP.search(text):                                                        # Columns : a table, to
            flush()                                                                 # the end of the run of
            rows = []                                                               # them.
            while i < len(block) and not (rows and is_item(block[i].strip())) and \
                    (GAP.search(block[i].strip()) or (rows and indent(block[i]) > indent(rows[0]) + 4)):
                rows.append(block[i])
                i += 1
            writer.table(rows)
            continue

        paragraph.append(line)
        i += 1
    flush()


# *******************************************************************************************
#
#                                   The PDF (reportlab)
#
# *******************************************************************************************

def inline(text):
    """Markdown's few inline marks (**bold**, *italic*, `code`) as reportlab's, the rest
    escaped."""
    text = text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
    text = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", text)
    text = re.sub(r"(?<![\w*])\*(\[.+?\])\*(?![\w*])", r"<i>\1</i>", text)
    text = re.sub(r"`([^`]+)`", r'<font face="Courier">\1</font>', text)
    return text


def figure_image(scan, page, box, folder):
    """Cut a figure out of the scanned PDF (pdftoppm, at FIGURE_DPI) : the PNG's name."""
    import subprocess
    scale = FIGURE_DPI / 72.0
    x0, y0, x1, y1 = box
    stem = os.path.join(folder, "figure%d" % page)
    subprocess.run(["pdftoppm", "-r", str(FIGURE_DPI), "-f", str(page), "-l", str(page), "-gray", "-png",
                    "-singlefile", "-x", str(int(x0 * scale)), "-y", str(int(y0 * scale)),
                    "-W", str(int((x1 - x0) * scale)), "-H", str(int((y1 - y0) * scale)), scan, stem], check=True)
    return stem + ".png"


def write_pdf(lines, contents, target, scan):
    """The Markdown made above (a small part of it : headings, paragraphs, lists and fixed
    width blocks) as a PDF, A4 : a contents list, bookmarks for the headings, page numbers."""
    from reportlab.lib.pagesizes import A4
    from reportlab.lib.styles import getSampleStyleSheet, ParagraphStyle
    from reportlab.lib.units import mm
    from reportlab.platypus import BaseDocTemplate, Frame, PageTemplate, Paragraph, Preformatted, Spacer, \
        PageBreak, KeepTogether
    from reportlab.platypus.tableofcontents import TableOfContents
    from reportlab.platypus import Image
    from reportlab.lib.enums import TA_CENTER
    import tempfile
    folder = tempfile.mkdtemp()                                                     # For the figures.
    captions = {caption: (page, box) for page, (_, _, caption, box) in FIGURES.items()}

    styles = getSampleStyleSheet()
    body = ParagraphStyle("body", parent=styles["BodyText"], fontName="Times-Roman", fontSize=10.5,
                          leading=13.5, spaceAfter=5)
    item = ParagraphStyle("item", parent=body, leftIndent=14, bulletIndent=2, spaceAfter=3)
    subitem = ParagraphStyle("subitem", parent=item, leftIndent=30, bulletIndent=16)
    code = ParagraphStyle("code", parent=styles["Code"], fontName="Courier", fontSize=8, leading=9.6,
                          leftIndent=6, spaceBefore=3, spaceAfter=7)
    heads = {
        1: ParagraphStyle("h1", parent=styles["Heading1"], fontName="Helvetica-Bold", fontSize=17, leading=21,
                          spaceBefore=6, spaceAfter=10),
        2: ParagraphStyle("h2", parent=styles["Heading2"], fontName="Helvetica-Bold", fontSize=13, leading=16,
                          spaceBefore=12, spaceAfter=6),
        3: ParagraphStyle("h3", parent=styles["Heading3"], fontName="Helvetica-Bold", fontSize=11, leading=14,
                          spaceBefore=10, spaceAfter=4),
    }
    title = ParagraphStyle("title", parent=heads[1], fontSize=24, leading=30, spaceAfter=14)
    note = ParagraphStyle("note", parent=body, fontName="Times-Italic", fontSize=9.5, leading=12)
    figure_caption = ParagraphStyle("caption", parent=note, alignment=TA_CENTER, spaceBefore=4, spaceAfter=10)

    class Guide(BaseDocTemplate):
        """Headings go in the contents (levels 1 and 2) and the bookmarks (all)."""
        def afterFlowable(self, flowable):
            level = getattr(flowable, "level", None)
            if level is None:
                return
            text = flowable.getPlainText()
            key = flowable.key                                                      # (The same each pass.)
            self.canv.bookmarkPage(key)
            outline = min(level - 1, getattr(self, "lastOutline", -1) + 1)            # (No level skipped.)
            self.lastOutline = outline
            self.canv.addOutlineEntry(text, key, level=outline, closed=outline > 0)
            if level <= 2:
                self.notify("TOCEntry", (level - 1, text, self.page, key))

    def page_number(canvas, doc):
        canvas.saveState()
        canvas.setFont("Helvetica", 8)
        canvas.drawCentredString(A4[0] / 2, 12 * mm, str(doc.page))
        canvas.restoreState()

    doc = Guide(target, pagesize=A4, leftMargin=18 * mm, rightMargin=18 * mm, topMargin=18 * mm,
                bottomMargin=20 * mm, title="Mindset Software Developer's Guide", author="Mindset Corporation")
    frame = Frame(doc.leftMargin, doc.bottomMargin, doc.width, doc.height, id="body")
    doc.addPageTemplates([PageTemplate(id="page", frames=[frame], onPage=page_number)])

    story = [Paragraph("Mindset Software Developer's Guide", title),
             Paragraph(inline("Made from the OCR text of the scanned guide (bitsavers) by "
                              "`source/scripts/guide_convert.py`, with the figures cut from the scan. The OCR's "
                              "mistakes are only partly put right : check the scan where it matters."), note),
             Spacer(1, 8)]
    toc = TableOfContents()
    toc.levelStyles = [ParagraphStyle("toc1", parent=body, fontName="Helvetica-Bold", fontSize=10, leading=13),
                       ParagraphStyle("toc2", parent=body, fontSize=9.5, leading=11.5, leftIndent=14)]
    story += [Paragraph("Contents", heads[2]), toc, PageBreak()]

    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):                                                  # A fixed width block.
            block = []
            i += 1
            while i < len(lines) and not lines[i].startswith("```"):
                block.append(lines[i])
                i += 1
            i += 1
            story.append(Preformatted("\n".join(block), code))
            continue
        i += 1
        if not line.strip():
            continue
        heading = re.match(r"^(#{1,3}) (.*)$", line)
        if heading:
            level = len(heading.group(1))
            if level == 1 and len(story) > 6:
                story.append(PageBreak())                                           # Each section on a new page.
            paragraph = Paragraph(inline(heading.group(2)), heads[level])
            paragraph.level = level
            paragraph.key = "h%d" % len(story)
            story.append(paragraph)
            continue
        sub = re.match(r"^\s+- ([a-h])\. (.*)$", line)
        if sub:
            story.append(Paragraph(inline(sub.group(2)), subitem, bulletText=sub.group(1) + "."))
            continue
        bullet = re.match(r"^- (.*)$", line)
        if bullet:
            story.append(Paragraph(inline(bullet.group(1)), item, bulletText="\u2022"))
            continue
        number = re.match(r"^(\d{1,2})\. (.*)$", line)
        if number:
            story.append(Paragraph(inline(number.group(2)), item, bulletText=number.group(1) + "."))
            continue
        if re.match(r"^\*\*[^*]+:\*\*$", line):                                    # A label : kept with
            story.append(KeepTogether([Paragraph(inline(line), body)]))             # what follows.
            continue
        figure = re.match(r"^\*\[(Figure [^:]+: .*?) : a picture, in the PDF\.\]\*$", line)
        if figure and figure.group(1) in captions and scan:                         # A figure : the picture,
            page, box = captions[figure.group(1)]                                   # at the scan's size (or
            width, height = box[2] - box[0], box[3] - box[1]                        # smaller, to fit).
            fit = min(1.0, doc.width / width, (doc.height * 0.85) / height)
            picture = Image(figure_image(scan, page, box, folder), width=width * fit, height=height * fit)
            story.append(KeepTogether([Spacer(1, 4), picture, Paragraph(inline(figure.group(1)), figure_caption)]))
            continue
        story.append(Paragraph(inline(line), note if line.startswith("*[") else body))
    doc.multiBuild(story)
    import shutil
    shutil.rmtree(folder)


def main():
    source, target = sys.argv[1], sys.argv[2]
    scan = sys.argv[3] if len(sys.argv) > 3 else os.path.splitext(source)[0] + ".pdf"  # For the figures.
    if not os.path.exists(scan):
        scan = None
    text = open(source, encoding="utf-8", errors="replace").read()
    lines = join_pages(pages_of(text))
    writer = Writer()
    state = {}
    for block in blocks_of(lines):
        convert_block(block, writer, state)

    if target.endswith(".pdf"):                                                     # The PDF,
        write_pdf(writer.out, writer.contents, target, scan)
        return
    head = ["# Mindset Software Developer's Guide", "",                             # or the Markdown.
            "*Converted from the OCR text of the scanned guide (bitsavers), by "
            "`source/scripts/guide_convert.py`. The figures are left out (see the PDF), and "
            "the OCR's mistakes are only partly put right : check the PDF where it matters.*", "",
            "## Contents", ""]
    for level, title, anchor in writer.contents:
        if level <= 2:
            head.append("%s- [%s](#%s)" % ("  " * (level - 1), title, anchor))
    head.append("")
    open(target, "w", encoding="utf-8").write("\n".join(head + writer.out).rstrip() + "\n")


if __name__ == "__main__":
    main()
