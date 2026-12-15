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

# The notices and the upstream sources the image was built from, unedited, as
# path|SHA-256. The start files keep their original assembler syntax.
set(JW_COMPILED_RECORDED_FILES
  "NOTICES.md|f5e19a5355bee5d33290f5f5e130bd2618dc09334e5ca62eff6169efe4557b6e"
  "COPYING.RUNTIME|9d6b43ce4d8de0c878bf16b54d8e7a10d9bd42b75178153e3af6a815bdc90f74"
  "COPYING3|3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"
  "jaguar-tools/examples/hello.c|a8f3de7954a1621fea5d52fb46ff675f1bfd6d33afcf1d74125bcc713b1dbbcf"
  "jaguar-tools/rt/crt0.s|69692ea5afddd1addfb45077615ed63e819cc5bc7019b10d838b63f299a446c0"
  "jaguar-tools/rt/crt_end.s|77d9a5e5a043f0b86f8f317dd1571255e8960406f83a9df2b55aec7a15cd0b49"
  "jaguar-tools/rt/libc.c|a7b35795c523b2b1c0caff769072287f1c57bcae6106af4f79f4928b7783d441"
  "jaguar-tools/rt/include/jaguar.h|f3cb6881251c33eae88272298e48ebad20ea3b7040942306129816444d0add99"
  "jaguar-tools/rt/include/stdint.h|32d37b4e112edf8e19312ef760cb53592a087f6ed6a23dd1db73a4642af1b7fe"
  "jaguar-tools/rt/include/string.h|9177e1cb55a58d53dbd645be38f8ac07dc9c475f5448ab19036dc76b8563fa4e"
  "jaguar-tools/rt/include/stddef.h|f1e594fc0b5f935ab7ca425e95d8fe8d46ba15fd540bd1280c3137f116cbb906")
