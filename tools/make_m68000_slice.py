#!/usr/bin/env python3
"""Extract the compared SingleStepTests m68000 cases into one binary slice.

Upstream: https://github.com/SingleStepTests/m68000 at commit
64b253116a3de04aaac4346c43680960dc9b67e5, files v1/NAME.json.bin, MIT license
(tests/SingleStepTests-MIT.txt). Slices are additive and immutable: the set
named base wrote tests/data/m68000-slice.bin and later sets write further
files, never changing an earlier one.

Fetch recipe. Create a new empty directory outside the repository, list the
sources of a set, download each one at the pinned commit and write it as
CORPUS_DIRECTORY/NAME.json.bin:

    python3 -I tools/make_m68000_slice.py --list-sources SET
    curl -sf --max-time 60 -o CORPUS_DIRECTORY/NAME.json.bin \\
      https://raw.githubusercontent.com/SingleStepTests/m68000/COMMIT/v1/NAME.json.bin

The downloads are untrusted data: they are only parsed, by `python3 -I`, never
executed. Every source file is checked against its pinned SHA-256 before it is
parsed. Then run

    python3 -I tools/make_m68000_slice.py [--set SET] CORPUS_DIRECTORY OUTPUT
    python3 -I tools/make_m68000_slice.py --emit-pins SET CORPUS_DIRECTORY
    python3 -I tools/make_m68000_slice.py --emit-forms SET
    python3 -I tools/make_m68000_slice.py --self-test

SET defaults to base. --emit-pins prints the C pin initializers from the actual
per-pair selection, to be reviewed and copied into tests/m68000_pins.h.
--emit-forms prints one tests/cpu_breadth.h form row per named pair of the set,
so the pin table and the form table come from one definition. Pairs of the
effective-address sets carry a name, an instruction word count and the manual
mnemonic as optional further elements: (mask, value, name, words, mnemonic).

Exception rule. A case whose bus log holds an exception frame (three
function-code-5 writes followed by two function-code-5 word reads at a and
a+2, a below 0x400 and divisible by 4) is filtered. Other low-memory reads,
such as an absolute-word source or the MOVEP source bytes, are ordinary data
accesses and are kept. Only the divide-by-zero vector of DIVU and DIVS is
tolerated. Transaction kinds follow the upstream decode.py: 0 idle, 1 write,
2 read, 3 TAS, 4 read address error, 5 write address error.

Standard library only. The output layout is read by tests/test_m68000.c.
"""
import hashlib
import os
import struct
import sys

COMMIT = "64b253116a3de04aaac4346c43680960dc9b67e5"
SELECTED_MAXIMUM = 200
REGISTERS = 19          # d0-d7, a0-a6, usp, ssp, sr, pc
SR = 17
MAX_FILE_BYTES = 16 * 1024 * 1024
MAX_TESTS = 100000
MAX_NAME = 256
MAX_WORDS = 64
MAX_TRANSACTIONS = 4096
SUPERVISOR_DATA = 5
WRITE, READ = 1, 2
TOLERATED_EXCEPTIONS = ("DIVU", "DIVS")


def require(condition, message):
    if not condition:
        raise SystemExit("m68000 slice: " + message)


def bcc(high):
    """Byte displacement: the opcode low byte is nonzero."""
    return ("byte", 0x6000 | (high << 8))


def ea_pairs(value, modes, register_field=False):
    """Expand one instruction form over effective-address modes into pairs.

    Modes 0 to 6 give mask 0xFFF8 (0xF1F8 when bits 11-9 vary); the names
    absw, absl, pcd16, pcidx and imm give the mode-7 forms with mask 0xFFFF
    (0xF1FF). register_field may also be an integer: the opcode bits left free
    (0x0F00 for the condition field of Scc, mask 0xF0F8)."""
    mode7 = {"absw": 0, "absl": 1, "pcd16": 2, "pcidx": 3, "imm": 4}
    free = 0 if not register_field else 0x0E00 if register_field is True else register_field
    pairs = []
    for mode in modes:
        if isinstance(mode, int):
            require(0 <= mode <= 6, "mode out of range")
            pairs.append((0xFFF8 & ~free, value | mode << 3))
        else:
            require(mode in mode7, "unknown mode " + mode)
            pairs.append((0xFFFF & ~free, value | 0x38 | mode7[mode]))
    return pairs


MODE_TEXT = {0: "Dn", 2: "(An)", 3: "(An)+", 4: "-(An)", 5: "d16(An)", 6: "d8(An,Xn)", "absw": "abs.W",
             "absl": "abs.L", "pcd16": "d16(PC)", "pcidx": "d8(PC,Xn)", "imm": "#imm"}
# Effective-address groups of the manual: data, memory alterable, data alterable.
DATA = [0, 2, 3, 4, 5, 6, "absw", "absl", "pcd16", "pcidx", "imm"]
MALT = [2, 3, 4, 5, 6, "absw", "absl"]
DALT = [0] + MALT
# Control modes: the effective addresses JMP and JSR may name.
CTRL = [2, 5, 6, "absw", "absl", "pcd16", "pcidx"]


def extension_words(mode, size):
    """Extension words of an effective-address mode for an operand of `size` bytes."""
    if mode == "imm":
        return 2 if size == 4 else 1
    if mode == "absl":
        return 2
    return 1 if mode in (5, 6, "absw", "pcd16", "pcidx") else 0


def named_pairs(mnemonic, prm, shape, value, modes, size, register_field=False, skip=(), immediate=False,
                suffix=None):
    """Pairs of one instruction form with names and word counts, in mode order.

    shape is "ea,Dn", "Dn,ea", "#imm,ea" or "ea" and gives the name text; value
    is the opcode word with mode and register zero; `prm` is the manual mnemonic
    cited as evidence; `skip` lists modes left out
    because another slice already owns the pair. Names follow tests/cpu_pairs.h,
    size letter after the mnemonic."""
    if suffix is None:
        suffix = {1: "b", 2: "w", 4: "l"}[size]
    out = []
    for mode in modes:
        if mode in skip:
            continue
        mask, word = ea_pairs(value, [mode], register_field)[0]
        place = MODE_TEXT[mode]
        text = {"ea,Dn": place + ",Dn", "Dn,ea": "Dn," + place, "#imm,ea": "#imm," + place, "ea": place,
                "ea,CCR": place + ",CCR"}[shape]
        words = 1 + extension_words(mode, size) + (extension_words("imm", size) if immediate else 0)
        out.append((mask, word, mnemonic + suffix + " " + text, words, prm))
    return out


# (family, source SHA-256, pairs), or (family, source file stem, SHA-256, pairs)
# when the family name differs from its source file. A pair is (mask, value) on
# the opcode word.
BASE = [
    ("ADDA.l", "a68dc7807e3705d56c9fd0615316c9fd17aed120fce74ef26fe4b796dfd0b3b2",
     [(0xF1F8, 0xD1C8), (0xF1F8, 0xD1C0)]),
    ("ADD.l", "cc19a1d614a9ce4a68e3e85a108a3d88811348a748b38950372c09bd947e711e",
     [(0xFFF8, 0x0680), (0xF1F8, 0xD090), (0xF1F8, 0xD088), (0xF1F8, 0xD080), (0xF1F8, 0xD0A8),
      (0xF1F8, 0x5088), (0xF1FF, 0x50B9)]),
    ("ADD.w", "bd596a3d2ed49b0e9619643dd1d85b07b05993465fde440ab011221561e629a2",
     [(0xFFF8, 0x0640), (0xF1F8, 0xD040)]),
    ("AND.l", "bde6f203725d64dcd0e09244f5c127a0323ab16037626075cc965a3782fbcb38",
     [(0xFFF8, 0x0280), (0xF1F8, 0xC080), (0xF1F8, 0xC0A8)]),
    ("ASR.l", "81c9ae3dd7be601e2d6b4ddd58b97ab42bd06cc4cdc0cadef35e7fe46fe0ac01",
     [(0xF1F8, 0xE080)]),
    ("Bcc", "1f3df93507e9be800d8cced3d7f9f59d2b562e3f23b46badc23b5bb459383ed9",
     [bcc(0x64), bcc(0x65), bcc(0x6E), bcc(0x63), bcc(0x66), bcc(0x6A), bcc(0x60), (0xFFFF, 0x6000)]),
    ("BTST", "085509a4341a447a3b9c83ffd73bda15402ddb409e30e875e507a290ac32b074",
     [(0xFFF8, 0x0800)]),
    ("CLR.l", "f41e6a53171fb720d14ca8897e4ccc5c70aff6f78c6f241da9d4ddcba6058d0f",
     [(0xFFF8, 0x42A0)]),
    ("CLR.w", "e7ac8f9efb9c71f88bc3930844e5b2f27eb61635761ab9a36ada767185acdd7a",
     [(0xFFF8, 0x4240)]),
    ("CMPA.l", "efd3c67626c60e4ec07e6174b8f98a8b302ba712310a041e3a516154524a40b2",
     [(0xF1F8, 0xB1C8)]),
    ("CMP.l", "fa6c930fc6ac273308a29d1a3e535dc3be4632071299a572b7da934e5cb743d8",
     [(0xFFF8, 0x0C80), (0xF1F8, 0xB088), (0xF1F8, 0xB0A8)]),
    ("CMP.w", "628adb87b4aa54c8f050ceb5be543139204461eb56502c15abaaa68560785d38",
     [(0xFFF8, 0x0C40)]),
    ("DBcc", "69464a7cfc6bfdff0edb7ef4a0c8e49baa15d9809913c3261de29e76c263ca0a",
     [(0xFFF8, 0x51C8)]),
    ("DIVU", "91358e1e9296a0d130c08416fef2db866de6fdc6b1876e342d90ac3ef0038c6f",
     [(0xF1F8, 0x80C0)]),
    ("JSR", "41943a8c373c29736aa70986553f31bb03d6be5f4a70aed1ce383ec05bdd0f67",
     [(0xFFF8, 0x4E90), (0xFFFF, 0x4EB9)]),
    ("LEA", "4f30ade96e6cf65c0628b940858899f1e0db2b40b014207509c9881c4b72be29",
     [(0xF1FF, 0x41F9), (0xF1F8, 0x41E8), (0xF1F8, 0x41F0)]),
    ("LSL.l", "559f2d0bc1d729d2342a5a8ce3e8fe9a58eb47e29a8c4305ed861b7e5e7f6abb",
     [(0xF1F8, 0xE188)]),
    ("LSR.l", "2b8f9bbed2b781fa7282bb93cb834ad4f9ee737dd24bbdea9265f5460142a1a9",
     [(0xF1F8, 0xE088)]),
    ("MOVEA.l", "3329a76915e9b78dbf8ef0db4260339ab0458c9b4bfb22aabddfcf0f534c344c",
     [(0xF1F8, 0x2048), (0xF1F8, 0x2040)]),
    ("MOVEA.w", "2de2210c3d129584c292faf6d2124af1d59c2ab715ff9025f642bdf5e230c23e",
     [(0xF1FF, 0x307C)]),
    ("MOVE.b", "b4400d361e6ef1f6dada70c613e95039161ad8142dfcb64b5cfa27bd5ee24959",
     [(0xF1F8, 0x10E8)]),
    ("MOVE.l", "5b3c5b8de96ca76bfc2b12033541f31048d12a17172f6f286f59314450e8cc15",
     [(0xF1FF, 0x203C), (0xFFFF, 0x23FC), (0xF1F8, 0x2018), (0xF1F8, 0x2010), (0xF1F8, 0x20C8),
      (0xF1F8, 0x2108), (0xF1F8, 0x2008), (0xF1F8, 0x2148), (0xF1F8, 0x2080), (0xF1F8, 0x2100),
      (0xF1F8, 0x2000), (0xFFF8, 0x23C0), (0xF1F8, 0x2140), (0xF1F8, 0x2028)]),
    ("MOVE.w", "11c25e839789cb3902d12c0901b707fc5d039008424013375a03d6216efdf653",
     [(0xF1F8, 0x30C0), (0xF1F8, 0x3000), (0xFFF8, 0x33C0), (0xF1F8, 0x3028)]),
    ("MOVEM.l", "b89ca3a4acbdd0e303a41d9fccfb67184dc7706d50cbab48c116e19a5f592bdd",
     [(0xFFF8, 0x4CD8), (0xFFF8, 0x48E0)]),
    ("MOVE.q", "bfbe824891e79b72b7163cf40f2c338a40ce50510926cee2981ecc55fb687c13",
     [(0xF100, 0x7000)]),
    ("MOVEtoSR", "cf7ce17aacfc6be5a9db9456bd7d7d70206c13e456691245011064e6c0a43d75",
     [(0xFFFF, 0x46FC)]),
    ("MULU", "9995eb90ff8c4293c7f6440d667ef47a2e6f34d01f2389b07d38d58740ceb7e1",
     [(0xF1F8, 0xC0C0), (0xF1F8, 0xC0E8)]),
    ("NEG.b", "8f4e24d794d6f6d3c824398848b95e6fdfab0af7d2bcf1399d1c68a58b9bf683",
     [(0xFFF8, 0x4400)]),
    ("NEG.l", "52bbcf950c31a102340283135284798680f936789955e7918c0b55e69898e215",
     [(0xFFF8, 0x4480)]),
    ("NOP", "9cebf91f85b38304e2496c87613621cbb983d0274a083295492ca25e2331c2b2",
     [(0xFFFF, 0x4E71)]),
    ("NOT.b", "973f147aa25b58c3fc708edb240b884836ffdc472d5bc923f14b38d56d8680b9",
     [(0xFFF8, 0x4600)]),
    ("PEA", "13f7db5a0c05df2b381778ccdfd228f3751d0f36a104803e5fc4d5d0545c0d88",
     [(0xFFFF, 0x4878), (0xFFFF, 0x4879)]),
    ("RTS", "772f0bde0b6c82227edbcd374364f6ae07da6c5fa01ca469a368a053d57c5b63",
     [(0xFFFF, 0x4E75)]),
    ("STOP", "c4a394a54af3dc2f8d3db57ab0bbc0cf291bef47af7f5e2b5381b73752573de3",
     [(0xFFFF, 0x4E72)]),
    ("SUBA.l", "788a2d5fac9563260f7771456425f484e812887a45a77b82d33cea1e70df4022",
     [(0xF1F8, 0x91C8), (0xF1F8, 0x91C0)]),
    ("SUB.l", "564976803df46dca0db22fcbdcc8ddfbd87d10ad6dcf62ed63f7c963b13da0e8",
     [(0xF1F8, 0x9088), (0xF1F8, 0x9080), (0xF1F8, 0x5188), (0xF1F8, 0x5180)]),
    ("SWAP", "c68b48eca1bbfc9c43d9fd671a5b4bff2ca85b6c4a30415271da54317608205e",
     [(0xFFF8, 0x4840)]),
    ("TST.b", "289681ae49b0a58b412663488c288bade03748638399aeeb4ed8fdd64d17dc2d",
     [(0xFFF8, 0x4A00)]),
    ("TST.w", "0d16c2cfd8112aa82fbdda4883635ba31dba5810e14288762e0744429c2c7a78",
     [(0xFFF8, 0x4A40)]),
]

TRACER = [
    ("EXT.w", "d7210993a82ca83ba10d34171558f6f3fa2539f02b7a6a3886b1f61d716c35e9", [(0xFFF8, 0x4880)]),
    ("EXT.l", "8aa149103720d7cdfd17ce1646ab381e0bf0baa41039c20e153851ff8d46b4af", [(0xFFF8, 0x48C0)]),
]

def rx(name, digest, base):
    """A two-pair family: the Dn,Dn form and the -(An),-(An) form."""
    return (name, digest, [(0xF1F8, base), (0xF1F8, base | 8)])


STACK = [
    rx("ADDX.b", "c58e24dcb3e5ea07788d9ee98bde51305c3fd3ebdf18979b7dc95ed279fe8cea", 0xD100),
    rx("ADDX.w", "f3d1f3a1f255452fcb0b83479510b006bc777d0a7fd1092a12942b3ff4af1785", 0xD140),
    rx("ADDX.l", "9fcaee5fe1c5f3c601ba68e21f77f7f73cda56c304a990991448854e290aab2e", 0xD180),
    rx("SUBX.b", "d9a014be40dbf81806cecd5368dd36d3f1754ec722a26530bb4bf230b86d2cc6", 0x9100),
    rx("SUBX.w", "1dcd356421bb89060f77f39168c13e9ca3449154b02988b1e1f252bb16526c61", 0x9140),
    rx("SUBX.l", "a54c7d57e876476db168e6da544da6455788158cba5f5468227ec78bca0872c9", 0x9180),
    rx("ABCD", "8d84455744247f93c3127efdd13ec706296dc9e85b8bd66ef04b60a2c5a14a1d", 0xC100),
    rx("SBCD", "09954ec662dfded16bdd367792ce120b83659213a3a41ebd0b9caafdcb36fa46", 0x8100),
    ("EXG", "6d1990dc8615dd2e0cb7193255e537827902f863ba09414c5e6091287b41de87",
     [(0xF1F8, 0xC140), (0xF1F8, 0xC148), (0xF1F8, 0xC188)]),
    ("MOVEP.w", "56e94fc662c68e7657c61d09849c8b20c986987be133b3f871aeab8956623d4c",
     [(0xF1F8, 0x0108), (0xF1F8, 0x0188)]),
    ("MOVEP.l", "3af21c3ebb5fb4c142df3c2dbce25a5fb651c4a804d3691ca3f3a06c6365b16a",
     [(0xF1F8, 0x0148), (0xF1F8, 0x01C8)]),
    ("LINK", "cb1ab4e4f812c11eef19b980e52401c0ce2ea82551be26fadb9406daa2e6d550",
     [(0xFFF8, 0x4E50)]),
    ("UNLINK", "ed9327770747232b80cec2c1b0c8fabdfef2f1067af78a6b21f7c20b407d78e4",
     [(0xFFF8, 0x4E58)]),
    ("BSR", "5e071f3914e0495a22e7e7d61848c3193e9c3b8f27a70bfa35d083f1e66b458f",
     [bcc(0x61), (0xFFFF, 0x6100)]),
    ("RTR", "05f83705c724ca94f9af80b9afab3800fee92c94c9a398a8fd774c9604727f6c",
     [(0xFFFF, 0x4E77)]),
    ("ANDItoCCR", "22e73b8f5c22b375d23f901856f13a9fbe463e4ae1f8a88a12dc640bc8bd878d",
     [(0xFFFF, 0x023C)]),
    ("ORItoCCR", "34a23aee7ddcfdf113e988ab71d8f093512193d421b17f3abfdf356ff3663c92",
     [(0xFFFF, 0x003C)]),
    ("EORItoCCR", "9874e4db5b0dc5b6f68b8d8de947a1a80b50ca5d9fe0fd1faf5946112d2ca91f",
     [(0xFFFF, 0x0A3C)]),
]


def ea_family(name, stem, digest, groups):
    """One family of the ea set; groups is a list of named_pairs() results."""
    return (name, stem, digest, [pair for group in groups for pair in group])


def logical(size, prm, mnemonic, immediate_mnemonic, to_register, to_memory, immediate, skip_register=(),
            skip_memory=(), skip_immediate=()):
    """The pair groups of OR, AND or EOR in one size. to_register is the base
    opcode of `<ea>,Dn` over DATA (None for EOR), to_memory that of `Dn,<ea>`
    (over MALT for OR and AND, DALT for EOR) and immediate that of the
    immediate-to-effective-address form over DALT."""
    groups = []
    if to_register is not None:
        groups.append(named_pairs(mnemonic, prm, "ea,Dn", to_register, DATA, size, True, skip_register))
        groups.append(named_pairs(mnemonic, prm, "Dn,ea", to_memory, MALT, size, True, skip_memory))
    else:
        groups.append(named_pairs(mnemonic, prm, "Dn,ea", to_memory, DALT, size, True, skip_memory))
    groups.append(named_pairs(immediate_mnemonic, prm + "I", "#imm,ea", immediate, DALT, size, False, skip_immediate,
                              immediate=True))
    return groups


EA = [
    ea_family("OR.b", "OR.b", "62add1222e705a287e23b4385ea45cc4ea9bd26f9b7c845d0cab06effaa9a1e3",
              logical(1, "OR", "or", "ori", 0x8000, 0x8100, 0x0000)),
    ea_family("OR.w", "OR.w", "4d741c955f7edae2a2f5f12129f05fc28342a0ad5798552b2f177affa2cfd0d8",
              logical(2, "OR", "or", "ori", 0x8040, 0x8140, 0x0040)),
    ea_family("OR.l", "OR.l", "649a3e0bc99758e01b237d28b7452f002fde28d770200034382f9d944a8182f4",
              logical(4, "OR", "or", "ori", 0x8080, 0x8180, 0x0080)),
    ea_family("EOR.b", "EOR.b", "87bef8de9bb884665e411dd59a501aa2c10348cbe71127c332a139228df20250",
              logical(1, "EOR", "eor", "eori", None, 0xB100, 0x0A00)),
    ea_family("EOR.w", "EOR.w", "065fdad8329184f0154e04a1b678df32eb62a260f46ae487c2f854dcd28cce9f",
              logical(2, "EOR", "eor", "eori", None, 0xB140, 0x0A40)),
    ea_family("EOR.l", "EOR.l", "5de170b5c84f7a85f05936651fdb7b8653b5aa5b26360aaad525f94aed9a0373",
              logical(4, "EOR", "eor", "eori", None, 0xB180, 0x0A80)),
    ea_family("AND.b", "AND.b", "dcc72a8ecf74ca6efc61a743ffdc475c448d8c0b517ae44b72044f6fc62246e4",
              logical(1, "AND", "and", "andi", 0xC000, 0xC100, 0x0200)),
    ea_family("AND.w", "AND.w", "72f0e3ff75f1fff5f2ad221d5dcae703d7aff3256e77338a1a1594174a415e43",
              logical(2, "AND", "and", "andi", 0xC040, 0xC140, 0x0240)),
    # The base slice already lists AND.L <ea>,Dn for Dn and d16(An) and ANDI.L Dn.
    ea_family("AND.l+", "AND.l", "bde6f203725d64dcd0e09244f5c127a0323ab16037626075cc965a3782fbcb38",
              logical(4, "AND", "and", "andi", 0xC080, 0xC180, 0x0280, skip_register=(0, 5),
                      skip_immediate=(0,))),
    ea_family("NOT.w", "NOT.w", "5ff8f1b45297c0aef0078075976ff1751c18557b1049f1c1f4d6eef2bf66445b",
              [named_pairs("not", "NOT", "ea", 0x4640, DALT, 2)]),
    ea_family("NOT.l", "NOT.l", "1809fb0b9dc2f657c453b5881da11bb5d813dcd2d909159bc4a8d3320591c3fc",
              [named_pairs("not", "NOT", "ea", 0x4680, DALT, 4)]),
    # The base slice already lists NOT.B Dn.
    ea_family("NOT.b+", "NOT.b", "973f147aa25b58c3fc708edb240b884836ffdc472d5bc923f14b38d56d8680b9",
              [named_pairs("not", "NOT", "ea", 0x4600, DALT, 1, False, (0,))]),
    ea_family("DIVS", "DIVS", "7ed3590131098159d115b86b7be284750f7e410cea8d7e37a58f0f3f0a6b24ad",
              [named_pairs("divs", "DIVS", "ea,Dn", 0x81C0, DATA, 2, True)]),
]

def unary_family(name, stem, digest, *groups):
    return ea_family(name, stem, digest, groups)


UNARY = [
    unary_family("NEGX.b", "NEGX.b", "d01e2e4f9b9e453fbd43f3d4cda6b818ad1e26554cd21cc096e25f8c3b1f49c3",
                 named_pairs("negx", "NEGX", "ea", 0x4000, DALT, 1)),
    unary_family("NEGX.w", "NEGX.w", "8a85da17cd533d9444d78bb891620569b864da8c969f3a9330373e8d55a8c4d6",
                 named_pairs("negx", "NEGX", "ea", 0x4040, DALT, 2)),
    unary_family("NEGX.l", "NEGX.l", "ca59b55f388fe4d6849c4379fafb068ce2ef3d2fc6702898ed5aa63413c48d58",
                 named_pairs("negx", "NEGX", "ea", 0x4080, DALT, 4)),
    unary_family("NBCD", "NBCD", "de37b0a1706048ff0bfb5894996c60d4be2a83aadfd59a12160a3a08982139d4",
                 named_pairs("nbcd", "NBCD", "ea", 0x4800, DALT, 1, suffix="")),
    # The condition field, bits 11-8, is free: each pair covers all sixteen conditions.
    unary_family("Scc", "Scc", "5937ecdc30935cae65c9d6e2edce144eb7ea082660533d99f13df848e3648686",
                 named_pairs("scc", "Scc", "ea", 0x50C0, DALT, 1, 0x0F00, suffix="")),
    unary_family("BCHG", "BCHG", "a5508b0dda62f57553e7d4d7a4cb6fd2cf1f16c27d8beb883a6978853ed3a285",
                 named_pairs("bchg", "BCHG", "Dn,ea", 0x0140, DALT, 1, True, suffix=""),
                 named_pairs("bchg", "BCHG", "#imm,ea", 0x0840, DALT, 1, False, immediate=True, suffix="")),
    unary_family("BCLR", "BCLR", "2a5ce0b7e656a74c4bf4eb6cf0bf52cf00a3717b34d853cd563545047853902f",
                 named_pairs("bclr", "BCLR", "Dn,ea", 0x0180, DALT, 1, True, suffix=""),
                 named_pairs("bclr", "BCLR", "#imm,ea", 0x0880, DALT, 1, False, immediate=True, suffix="")),
    unary_family("BSET", "BSET", "90249455984d1b9fe03f85f4739a7535142653084b472fa8c17246aebdf57bab",
                 named_pairs("bset", "BSET", "Dn,ea", 0x01C0, DALT, 1, True, suffix=""),
                 named_pairs("bset", "BSET", "#imm,ea", 0x08C0, DALT, 1, False, immediate=True, suffix="")),
    # The base slice already lists BTST #imm,Dn; the rest of BTST is read here again.
    unary_family("BTST+", "BTST", "085509a4341a447a3b9c83ffd73bda15402ddb409e30e875e507a290ac32b074",
                 named_pairs("btst", "BTST", "Dn,ea", 0x0100, DATA, 1, True, suffix=""),
                 named_pairs("btst", "BTST", "#imm,ea", 0x0800, [m for m in DATA if m != "imm"], 1, False,
                             skip=(0,), immediate=True, suffix="")),
    unary_family("JMP", "JMP", "2d64918cd078fcb174a5bdb60a24141cecc982b89304dc8b3af68b4055feb5b4",
                 named_pairs("jmp", "JMP", "ea", 0x4EC0, CTRL, 4, suffix="")),
    unary_family("MULS", "MULS", "cbe138399d53590de3bdfd446d5cd13f11cd7a3753712405df2b130a62b18b2c",
                 named_pairs("muls", "MULS", "ea,Dn", 0xC1C0, DATA, 2, True)),
    unary_family("MOVEtoCCR", "MOVEtoCCR", "603ffea2c9109daa2358288934337a52976636c59d008a75a5ba71d70b304729",
                 named_pairs("move", "MOVE to CCR", "ea,CCR", 0x44C0, DATA, 2)),
]

# Shifts and rotates. Register forms are 0xE000 | count or register in bits 11-9 |
# direction (bit 8, 1 is left) | size in bits 7-6 | bit 5 (0 immediate count,
# 1 count in a data register) | operation in bits 4-3 | register; the memory forms
# are word size by one bit: 0xE0C0 | operation in bits 10-9 | direction.
SHIFT_OPERATION = {"AS": 0, "LS": 1, "ROX": 2, "RO": 3}
SHIFT_DIGESTS = {
    "ASL.b": "5bfda5992400671a0e54be142b625b2c26a225d11c35cc559e9eaa5c66203554",
    "ASL.w": "1f1c952d50a3419932e22633a9247b08212787be31517f6aaa294db42432b809",
    "ASL.l": "e44efd7fd77315877bebab514f5ede5941966a37eb1ccb0e8816a6f00d113815",
    "ASR.b": "bea8aa1c533071582d1adece5733457371883898ce0bff7045e224bf5320979d",
    "ASR.w": "3ad48e929e93d104c7df84d67e601d7f246826cc2466d2dadfdaecddcb072bc0",
    "ASR.l": "81c9ae3dd7be601e2d6b4ddd58b97ab42bd06cc4cdc0cadef35e7fe46fe0ac01",
    "LSL.b": "f294bf09b3b08149b7a53f8e7209eef979a035c14341ffbd84d885894cce0e17",
    "LSL.w": "c54f1c9edf495f4c47484c69562f68823cec8ce6903d9c408ecd79663e34e5ec",
    "LSL.l": "559f2d0bc1d729d2342a5a8ce3e8fe9a58eb47e29a8c4305ed861b7e5e7f6abb",
    "LSR.b": "3c66880461f46bcbc3edd02e89fdfe883ac324f3e9e3d872b4a5b3420ca3c241",
    "LSR.w": "9dd60d26081d4c8fc0b066f8a6a89b129aec0da4436ba2a514e3f98d79389b1c",
    "LSR.l": "2b8f9bbed2b781fa7282bb93cb834ad4f9ee737dd24bbdea9265f5460142a1a9",
    "ROL.b": "58b6b13f627a6a23d6a19188bc8cb00934fb97bab5d00cee499d2d159984ea7b",
    "ROL.w": "faa8775164afa38f336a8c73aaa651b4d00074bb5dd3b7f23b8c1cefaca9e01c",
    "ROL.l": "fe5f2199fc91ec4883bdb8de7c75dc9414a5f231d079aabe17d85ab81e74e99d",
    "ROR.b": "aabe4dfd9ff678450b75687cfb158396e4ea400eedeec527ce5af154c2e46bee",
    "ROR.w": "0e21a5bd6710b7292344fc8a628461f47909117e2d02d9143868ec5b27cb96ad",
    "ROR.l": "425585edcbbd9ff8af771f2cb64e4fa88da6f2060284c30e0a7b8062efd4b2ed",
    "ROXL.b": "b55b34221f11dcd0c840acd28ba2f7a6a45bd0c7f551b082f73457987f117c04",
    "ROXL.w": "f7abf0f729c8d4e6554d2a96d1f40156802e5c5f639bbfd2f5a8c03c070ec6ef",
    "ROXL.l": "48fa8ce9843d6ec36a3f50751fe13515bca04d0f38feddf4155639409cd3d258",
    "ROXR.b": "a144ad40461f7e9c5985a22409345884f6ce7a319fd3c6b4de9ef7188b34d747",
    "ROXR.w": "a21dc7cd3cb190aae08da002e4b88daa895d23cc9fd4687ad2fe40035d741629",
    "ROXR.l": "c8ea216503d02189e4cdbe66fefbd8cb7713a3815c30799d8e750f20ee802385",
}


def shift_family(operation, left, size, alias=False):
    """One shift family: the immediate-count and register-count forms of one
    operation and size and, for the word size, the seven memory forms. An alias
    family (the long sizes whose immediate form the base slice owns) lists only the
    register-count form and reads the base source file again."""
    kind = {"AS": "as", "LS": "ls", "ROX": "rox", "RO": "ro"}[operation]
    mnemonic = kind + ("l" if left else "r")
    prm = operation + ("L" if left else "R")
    code = SHIFT_OPERATION[operation]
    letter = {1: "b", 2: "w", 4: "l"}[size]
    base = 0xE000 | left << 8 | {1: 0, 2: 1, 4: 2}[size] << 6 | code << 3
    stem = prm + "." + letter
    name = stem + ("+" if alias else "")
    groups = []
    if not alias:
        groups.append([(0xF1F8, base, mnemonic + letter + " #imm,Dn", 1, prm)])
    groups.append([(0xF1F8, base | 0x20, mnemonic + letter + " Dn,Dn", 1, prm)])
    if size == 2:
        groups.append(named_pairs(mnemonic, prm, "ea", 0xE0C0 | code << 9 | left << 8, MALT, 2))
    return ea_family(name, stem, SHIFT_DIGESTS[stem], groups)


# The base slice owns the immediate-count long forms of ASR, LSL and LSR.
SHIFTS = [shift_family(operation, left, size, alias=(size == 4 and (operation, left) in (("AS", 0), ("LS", 0), ("LS", 1))))
          for operation, left in (("AS", 1), ("AS", 0), ("LS", 1), ("LS", 0), ("RO", 1), ("RO", 0), ("ROX", 1), ("ROX", 0))
          for size in (1, 2, 4)]

SETS = {"base": BASE, "tracer": TRACER, "stack": STACK, "ea": EA, "unary": UNARY, "shifts": SHIFTS}


def normalise(entry):
    """Return (family, source stem, SHA-256, pairs)."""
    if len(entry) == 3:
        return (entry[0], entry[0], entry[1], entry[2])
    require(len(entry) == 4, "family entry")
    return entry

FILTERS = ("mode_not_listed", "privilege", "address_error", "unsupported_status", "divide_by_zero")


class Reader:
    def __init__(self, data):
        self.data = data
        self.position = 0

    def take(self, layout):
        size = struct.calcsize(layout)
        require(size <= len(self.data) - self.position, "truncated source")
        values = struct.unpack_from(layout, self.data, self.position)
        self.position += size
        return values

    def count(self, maximum):
        (value,) = self.take("<I")
        require(value <= maximum, "count out of bounds")
        return value

    def block(self, magic):
        start = self.position
        length, found = self.take("<II")
        require(found == magic, "bad block magic")
        return start, length

    def end(self, block):
        require(self.position - block[0] == block[1], "block length mismatch")


def read_state(reader):
    block = reader.block(0x01234567)
    registers = list(reader.take("<%dI" % REGISTERS))
    prefetch = reader.take("<II")
    require(all(word <= 0xFFFF for word in prefetch), "prefetch word")
    ram = {}
    for _ in range(reader.count(MAX_WORDS)):
        address, word = reader.take("<IH")
        require(address < 0x1000000 and not address & 1 and address not in ram, "RAM address")
        ram[address] = word
    reader.end(block)
    return registers, prefetch, ram


def read_transactions(reader):
    """Return (kind, function code, address, width) of every bus transaction."""
    block = reader.block(0x456789AB)
    reader.take("<I")   # cycle count
    bus = []
    for _ in range(reader.count(MAX_TRANSACTIONS)):
        kind, _cycles = reader.take("<BI")
        require(kind <= 5, "transaction kind")
        if kind:
            function, address, _data, upper, lower = reader.take("<5I")
            bus.append((kind, function, address, upper + lower))
    reader.end(block)
    return bus


def read_tests(data):
    reader = Reader(data)
    magic, count = reader.take("<II")
    require(magic == 0x1A3F5D71 and count <= MAX_TESTS, "file header")
    for _ in range(count):
        block = reader.block(0xABC12367)
        name = reader.block(0x89ABCDEF)
        reader.take("%ds" % reader.count(MAX_NAME))
        reader.end(name)
        initial = read_state(reader)
        final = read_state(reader)
        bus = read_transactions(reader)
        reader.end(block)
        yield initial, final, bus
    require(reader.position == len(data), "trailing bytes")


def pair_index(pairs, opcode):
    for index, pair in enumerate(pairs):
        mask, value = pair[0], pair[1]
        if mask == "byte":
            if opcode & 0xFF00 == value and opcode & 0x00FF:
                return index
        elif opcode & mask == value:
            return index
    return None


def exception_vector(bus):
    """Return the vector address read by an exception frame, or None.

    A frame is three function-code-5 writes immediately followed by two
    function-code-5 word reads at a and a+2, with a below 0x400 and a
    divisible by 4. Idle cycles are not in the list."""
    for start in range(len(bus) - 4):
        window = bus[start:start + 5]
        if not all(kind == WRITE and function == SUPERVISOR_DATA for kind, function, _a, _w in window[:3]):
            continue
        (kind_a, function_a, a, width_a), (kind_b, function_b, b, width_b) = window[3:]
        if (kind_a == kind_b == READ and function_a == function_b == SUPERVISOR_DATA
                and width_a == width_b == 2 and b == a + 2 and a < 0x400 and a % 4 == 0):
            return a
    return None


def filter_reason(family, initial, bus):
    registers, prefetch, _ram = initial
    opcode = prefetch[0]
    writes_status = opcode in (0x4E72, 0x46FC)
    if writes_status and not registers[SR] & 0x2000:
        return "privilege"
    if any(kind in (4, 5) for kind, _function, _address, _width in bus):
        return "address_error"
    vector = exception_vector(bus)
    if vector is not None:
        require(family in TOLERATED_EXCEPTIONS and vector == 0x14, "unexpected exception in " + family)
        return "divide_by_zero"
    if writes_status:
        status = prefetch[1] & 0xA71F
        if not status & 0x2000 or status & 0x8000:
            return "unsupported_status"
    return None


def pack_words(words):
    require(len(words) <= 255, "word list")
    return struct.pack(">B", len(words)) + b"".join(
        struct.pack(">BHH", address >> 16, address & 0xFFFF, word) for address, word in words)


def pack_case(index, pair, initial, final):
    changed = [(register, value) for register, value in enumerate(final[0]) if value != initial[0][register]]
    require(all(address in final[2] for address in initial[2]), "final RAM drops an initial word")
    written = [(address, word) for address, word in final[2].items() if initial[2].get(address) != word]
    return (struct.pack(">HB%dIB" % REGISTERS, index, pair, *initial[0], len(changed))
            + b"".join(struct.pack(">BI", register, value) for register, value in changed)
            + pack_words(list(initial[2].items())) + pack_words(written))


def select(survivors):
    """Round-robin across the pairs, each pair in file order."""
    chosen = []
    depth = 0
    while len(chosen) < SELECTED_MAXIMUM and any(depth < len(queue) for queue in survivors):
        for queue in survivors:
            if depth < len(queue) and len(chosen) < SELECTED_MAXIMUM:
                chosen.append(queue[depth])
        depth += 1
    return chosen


def extract(directory, family, stem, digest, pairs):
    """Return (bytes, per-pair selected counts) for one family."""
    with open(os.path.join(directory, stem + ".json.bin"), "rb") as source:
        data = source.read(MAX_FILE_BYTES + 1)
    require(len(data) <= MAX_FILE_BYTES, "oversized source " + stem)
    require(hashlib.sha256(data).hexdigest() == digest, "digest mismatch for " + stem)
    counts = dict.fromkeys(FILTERS, 0)
    survivors = [[] for _ in pairs]
    total = 0
    for index, (initial, final, bus) in enumerate(read_tests(data)):
        total += 1
        pair = pair_index(pairs, initial[1][0])
        reason = "mode_not_listed" if pair is None else filter_reason(stem, initial, bus)
        if reason:
            counts[reason] += 1
        else:
            survivors[pair].append((index, pair, initial, final))
    chosen = select(survivors)
    name = family.encode("ascii")
    out = [struct.pack(">B", len(name)), name, bytes.fromhex(digest),
           struct.pack(">8I", total, *(counts[reason] for reason in FILTERS),
                       sum(len(queue) for queue in survivors), len(chosen))]
    out.extend(pack_case(*case) for case in chosen)
    print("%-8s total=%d kept=%d selected=%d" % (family, total, sum(len(q) for q in survivors), len(chosen))
          + "".join(" %s=%d" % (reason, counts[reason]) for reason in FILTERS))
    per_pair = [sum(1 for case in chosen if case[1] == index) for index in range(len(pairs))]
    return b"".join(out), per_pair


def pin_fragment(family, selected, pairs, per_pair):
    cells = ", ".join("{0x%04x,0x%04x,%d}" % (0xFF00 if pair[0] == "byte" else pair[0], pair[1], count)
                      for pair, count in zip(pairs, per_pair))
    return '{"%s", %d, 4, 0, {%s}},' % (family, selected, cells)


def form_rows(name):
    """C initializers of the form rows of a set, one per named pair."""
    rows = []
    for family, _stem, _digest, pairs in named_set(name):
        for pair in pairs:
            require(len(pair) == 5, "pair without a name in " + family)
            mask, value, text, words, prm = pair
            rows.append('    {"%s", 0x%04x, 0x%04x, %d, "PRM %s; corpus %s", FORM_CORPUS|FORM_PENDING},'
                        % (text, mask, value, words, prm, family))
    names = [row.split('"')[1] for row in rows]
    require(len(set(names)) == len(names), "repeated form name")
    return rows


def named_set(name):
    require(name in SETS, "unknown set " + name)
    entries = [normalise(entry) for entry in SETS[name]]
    require(len({entry[0] for entry in entries}) == len(entries), "repeated family name")
    return entries


def self_test():
    def frame(a, width=2):
        return [(WRITE, 5, 0x1000, 2), (WRITE, 5, 0x1002, 2), (WRITE, 5, 0x1004, 2),
                (READ, 5, a, width), (READ, 5, a + 2, width)]
    ordinary = [(READ, 6, 0x1000, 2), (READ, 5, 0x2000, 2)]
    require(exception_vector(ordinary + frame(0x14)) == 0x14, "frame at 0x14")
    require(exception_vector(frame(0x20)) == 0x20, "frame at 0x20")
    require(exception_vector(ordinary + [(READ, 5, 0xC, 2)]) is None, "absolute word source")
    require(exception_vector([(READ, 5, a, 2) for a in (0x1DE, 0x1E0, 0x1E2, 0x1E4)]) is None, "MOVEP source")
    require(exception_vector(frame(0x16)) is None, "unaligned vector")
    require(exception_vector(frame(0x15)) is None, "odd vector")
    require(exception_vector(frame(0x400)) is None, "vector at 0x400")
    require(exception_vector(frame(0x14, 1)) is None, "byte reads")
    require(exception_vector(frame(0x14)[1:]) is None, "two writes only")
    initial = ([0] * REGISTERS, (0x4E71, 0), {})
    require(filter_reason("NOP", initial, [(4, 5, 0xC, 2)] + frame(0x14)) == "address_error", "bus error first")
    require(filter_reason("DIVU", initial, frame(0x14)) == "divide_by_zero", "tolerated DIVU")
    require(filter_reason("NOP", initial, [(READ, 5, 0xC, 2)]) is None, "kept low read")
    require(sorted(ea_pairs(0x4000, [0, 3, "absw", "imm"])) == [
        (0xFFF8, 0x4000), (0xFFF8, 0x4018), (0xFFFF, 0x4038), (0xFFFF, 0x403C)], "ea pairs")
    require(ea_pairs(0xD000, ["absl"], True) == [(0xF1FF, 0xD039)], "ea pairs register field")
    pairs = named_pairs("ori", "ORI", "#imm,ea", 0x0080, [0, "absl"], 4, False, (0,), True)
    require(pairs == [(0xFFFF, 0x00B9, "oril #imm,abs.L", 5, "ORI")], "named pairs")
    require(named_pairs("or", "OR", "Dn,ea", 0x8100, MALT, 1, True)[1] == (0xF1F8, 0x8118, "orb Dn,(An)+", 1, "OR"),
            "named pair register field")
    require(pair_index([(0xF1F8, 0x8000, "x", 1, "OR"), (0xFFFF, 0x8039)], 0x8039) == 1, "pair index")
    require(len(form_rows("ea")) == sum(len(entry[3]) for entry in named_set("ea")), "form rows")
    print("self-test ok")


def main(arguments):
    if arguments == ["--self-test"]:
        self_test()
        return
    if len(arguments) == 2 and arguments[0] == "--list-sources":
        seen = {}
        for _family, stem, digest, _pairs in named_set(arguments[1]):
            require(seen.setdefault(stem, digest) == digest, "source with two digests")
        for stem, digest in seen.items():
            print(stem, digest)
        return
    if len(arguments) == 2 and arguments[0] == "--emit-forms":
        print("\n".join(form_rows(arguments[1])))
        return
    if len(arguments) == 3 and arguments[0] == "--emit-pins":
        for family, stem, digest, pairs in named_set(arguments[1]):
            blob, per_pair = extract(arguments[2], family, stem, digest, pairs)
            print(pin_fragment(family, sum(per_pair), pairs, per_pair))
        return
    selected = "base"
    if len(arguments) == 4 and arguments[0] == "--set":
        selected = arguments[1]
        arguments = arguments[2:]
    require(len(arguments) == 2, "usage: make_m68000_slice.py [--set SET] CORPUS_DIRECTORY OUTPUT")
    directory, output = arguments
    families = named_set(selected)
    blob = b"JWSS" + struct.pack(">H", 1) + COMMIT.encode("ascii") + struct.pack(">H", len(families))
    blob += b"".join(extract(directory, *family)[0] for family in families)
    with open(output, "wb") as target:
        target.write(blob)
    print("%s %d bytes sha256=%s" % (os.path.basename(output), len(blob), hashlib.sha256(blob).hexdigest()))


if __name__ == "__main__":
    main(sys.argv[1:])
