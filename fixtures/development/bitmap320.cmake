set(JW_GUEST_ID "bitmap320")
set(JW_GUEST_PROFILE "3")
set(JW_GUEST_SOURCE "fixtures/development/bitmap320.s")
set(JW_GUEST_LAYOUT "fixtures/development/layout.ld")
set(JW_GUEST_HEX "fixtures/development/bitmap320.hex")
set(JW_GUEST_RAW_BYTES "612")
set(JW_GUEST_RAW_SHA256 "645afa354c569a738aa71d7a9dc2a58db8273c017e21ea0c4a6a926e56234bb1")
set(JW_GUEST_ENVELOPE_BYTES "644")
set(JW_GUEST_ENVELOPE_SHA256 "8573a32f5023b07d86699bb7bae91f5fc3241e55997d9fed5a41dc8488ea5c8e")
set(JW_GUEST_SOURCE_RIGHTS "Original project-authored assembly for local development and testing")
set(JW_GUEST_ASSET_RIGHTS "Original arithmetic pattern and four literal corner words - no imported assets")
set(JW_GUEST_IMAGE_RIGHTS "Original instructions object list and JGD1 header - distribution license pending owner decision")
set(JW_GUEST_ORACLE "NXP MC68000 semantics and source-counted software ticks with independent RGB16 component arithmetic")
set(JW_GUEST_SOURCE_SHA256 "aa738e07ad43916909a874e6ab1739effb8ed9643cdadeec44a0d0a984947391")
set(JW_GUEST_LAYOUT_SHA256 "31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582")
set(JW_GUEST_HEX_SHA256 "a776a557fb9cacbd83c0a1a465f96a4a2f3ab8a9d0ad8729d924a92a6680ffba")

# Source-derived schedule. One committed instruction = one software tick.
# 4 setup + 240 * 962 fill + 4 corner writes + OLP + video enable = 230890.
# The field is emitted 63 ticks after enable, at step 230953.
