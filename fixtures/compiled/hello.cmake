# Recorded compiled C guest. hello.hex is the flat image linked from the
# upstream sources at this revision with libgcc; NOTICES.md states its terms.
set(JW_COMPILED_UPSTREAM_URL "https://github.com/budfolk/jaguar-tools")
set(JW_COMPILED_UPSTREAM_REVISION "d1ed211e505f66b8a651c4a9da3fe6d3cf21757f")

set(JW_COMPILED_HEX_SHA256 "716b6d10f383d24bacdd8621d372a3e64172e99ea0947fb7462075d7cd0e4427")
set(JW_COMPILED_RAW_BYTES 8956)
set(JW_COMPILED_RAW_SHA256 "ae2f679afbbc0a62f06f4520cd7ef176790dbffa403a26009d9e78eb2de591a9")
set(JW_COMPILED_ENVELOPE_BYTES 8988)
set(JW_COMPILED_ENVELOPE_SHA256 "204e389bde2df6f1f36f50479b50f99b3b31905f623c5075801efc37ed723165")

# $4000 and c_start at $4134.
set(JW_COMPILED_LOAD 16384)
set(JW_COMPILED_ENTRY 16692)
# Software steps allowed for the run; not a timing claim.
set(JW_COMPILED_STEP_BOUND 100000)
# c_result at $62EC: 'JCOK', 355149, 0 and one run.
set(JW_COMPILED_RESULT_ADDRESS 25324)
set(JW_COMPILED_RESULT_HEX "4a434f4b00056b4d0000000000000001")

set(JW_COMPILED_RIGHTS "MIT-0 upstream modules combined with libgcc under GPL-3.0-or-later with the GCC Runtime Library Exception 3.1")
