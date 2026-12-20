/* Opcode classification and decoder agreement test.
 *
 * Class mode checks the manual-derived table of tests/opcode_classes.c against
 * hand-authored words and the five-class counts. Agreement mode runs one
 * instruction step for each of the 65,536 words on profiles 1, 2 and 3 over real
 * RAM and requires:
 *   - every word the decoder accepts is legal or privileged in the table;
 *   - every word that faults as unsupported leaves the machine unchanged apart
 *     from the fault record (illegal, line-A and line-F words always do);
 *   - two subset checks, not set equality: every word profiles 2 or 3 accept is
 *     matched by an evidence row, and every evidence row matches an accepted
 *     word;
 *   - profile 1 accepts exactly the words of the legacy rows.
 * "Unimplemented" is derived: legal or privileged words that profiles 2 and 3 do
 * not accept.
 *
 * Profile 4 (the exceptions profile) is run over all 65,536 words in supervisor
 * and in user mode against the same table: an illegal word must raise vector 4,
 * a line-A word 10, a line-F word 11 and a privileged word in user mode 8, each
 * with the address of the word stacked; a legal or privileged word must never
 * raise those, and may raise only the data-dependent vectors (5, 6, 7, 32 to 47);
 * a legal word the decoder does not implement still faults unchanged. Profile 4
 * accepts every word profile 2 accepts and a counted set more, each covered by
 * a row of p4_added_rows.
 *
 * usage: jw-test-opcode-classes [--flip-class | --drop-evidence | --misclassify |
 *                                --grow-profile1 | --p4-flip-class |
 *                                --p4-drop-evidence | --p4-misclassify |
 *                                --p4-wrong-vector | --p4-drop-class-row |
 *                                --ratchet-mutate | --statement summary|forms|ratchet]
 * The flags other than --statement are negative controls and must exit 1. */
#include "opcode_classes.h"
#include "cpu_rows.h"
#include "cpu_pairs.h"
#include "cpu_breadth.h"
#include "cpu_exceptions.h"
#include <time.h>

/* The accepted-set ratchet packs the measured uint8_t[65536] set one bit per
 * word. Task 2 includes the generated fixture, which defines these too; the
 * guards keep the emitter buildable before that header exists. */
#ifndef JW_RATCHET_WORDS
#define JW_RATCHET_WORDS 65536u
#endif
#ifndef JW_RATCHET_BYTES
#define JW_RATCHET_BYTES 8192u
#endif

/* Standard FNV-1a 64 constants, defined once so the emitter and the checker
 * cannot disagree. The digest is a change detector, not accuracy evidence. */
#define JW_FNV1A64_OFFSET 14695981039346656037ull
#define JW_FNV1A64_PRIME 1099511628211ull

/* The generated expected set. */
#include "expected_accepted_sets.h"

/* The declared slice delta: the reviewed words by which the measured set may
 * differ from the committed expected set, one list per profile (profile order 1
 * to 4). It is hand-maintained test data, not generated, so regenerating the
 * expected set never rewrites it. Phase 50 declares the 1,952-word ADD/SUB
 * memory-destination slice on profiles 2, 3 and 4; the same reviewed list fills
 * those three rows. It is reset to empty once the expected set is regenerated. */
#define JW_DECLARED_DELTA_MAX 1952u
#define JW_DELTA_WORDS \
    0x9110,0x9111,0x9112,0x9113,0x9114,0x9115,0x9116,0x9117,0x9118,0x9119,0x911a,0x911b, \
    0x911c,0x911d,0x911e,0x911f,0x9120,0x9121,0x9122,0x9123,0x9124,0x9125,0x9126,0x9127, \
    0x9128,0x9129,0x912a,0x912b,0x912c,0x912d,0x912e,0x912f,0x9130,0x9131,0x9132,0x9133, \
    0x9134,0x9135,0x9136,0x9137,0x9138,0x9139,0x9150,0x9151,0x9152,0x9153,0x9154,0x9155, \
    0x9156,0x9157,0x9158,0x9159,0x915a,0x915b,0x915c,0x915d,0x915e,0x915f,0x9160,0x9161, \
    0x9162,0x9163,0x9164,0x9165,0x9166,0x9167,0x9168,0x9169,0x916a,0x916b,0x916c,0x916d, \
    0x916e,0x916f,0x9170,0x9171,0x9172,0x9173,0x9174,0x9175,0x9176,0x9177,0x9178,0x9179, \
    0x9190,0x9191,0x9192,0x9193,0x9194,0x9195,0x9196,0x9197,0x9198,0x9199,0x919a,0x919b, \
    0x919c,0x919d,0x919e,0x919f,0x91a0,0x91a1,0x91a2,0x91a3,0x91a4,0x91a5,0x91a6,0x91a7, \
    0x91a8,0x91a9,0x91aa,0x91ab,0x91ac,0x91ad,0x91ae,0x91af,0x91b0,0x91b1,0x91b2,0x91b3, \
    0x91b4,0x91b5,0x91b6,0x91b7,0x91b8,0x91b9,0x9310,0x9311,0x9312,0x9313,0x9314,0x9315, \
    0x9316,0x9317,0x9318,0x9319,0x931a,0x931b,0x931c,0x931d,0x931e,0x931f,0x9320,0x9321, \
    0x9322,0x9323,0x9324,0x9325,0x9326,0x9327,0x9328,0x9329,0x932a,0x932b,0x932c,0x932d, \
    0x932e,0x932f,0x9330,0x9331,0x9332,0x9333,0x9334,0x9335,0x9336,0x9337,0x9338,0x9339, \
    0x9350,0x9351,0x9352,0x9353,0x9354,0x9355,0x9356,0x9357,0x9358,0x9359,0x935a,0x935b, \
    0x935c,0x935d,0x935e,0x935f,0x9360,0x9361,0x9362,0x9363,0x9364,0x9365,0x9366,0x9367, \
    0x9368,0x9369,0x936a,0x936b,0x936c,0x936d,0x936e,0x936f,0x9370,0x9371,0x9372,0x9373, \
    0x9374,0x9375,0x9376,0x9377,0x9378,0x9379,0x9390,0x9391,0x9392,0x9393,0x9394,0x9395, \
    0x9396,0x9397,0x9398,0x9399,0x939a,0x939b,0x939c,0x939d,0x939e,0x939f,0x93a0,0x93a1, \
    0x93a2,0x93a3,0x93a4,0x93a5,0x93a6,0x93a7,0x93a8,0x93a9,0x93aa,0x93ab,0x93ac,0x93ad, \
    0x93ae,0x93af,0x93b0,0x93b1,0x93b2,0x93b3,0x93b4,0x93b5,0x93b6,0x93b7,0x93b8,0x93b9, \
    0x9510,0x9511,0x9512,0x9513,0x9514,0x9515,0x9516,0x9517,0x9518,0x9519,0x951a,0x951b, \
    0x951c,0x951d,0x951e,0x951f,0x9520,0x9521,0x9522,0x9523,0x9524,0x9525,0x9526,0x9527, \
    0x9528,0x9529,0x952a,0x952b,0x952c,0x952d,0x952e,0x952f,0x9530,0x9531,0x9532,0x9533, \
    0x9534,0x9535,0x9536,0x9537,0x9538,0x9539,0x9550,0x9551,0x9552,0x9553,0x9554,0x9555, \
    0x9556,0x9557,0x9558,0x9559,0x955a,0x955b,0x955c,0x955d,0x955e,0x955f,0x9560,0x9561, \
    0x9562,0x9563,0x9564,0x9565,0x9566,0x9567,0x9568,0x9569,0x956a,0x956b,0x956c,0x956d, \
    0x956e,0x956f,0x9570,0x9571,0x9572,0x9573,0x9574,0x9575,0x9576,0x9577,0x9578,0x9579, \
    0x9590,0x9591,0x9592,0x9593,0x9594,0x9595,0x9596,0x9597,0x9598,0x9599,0x959a,0x959b, \
    0x959c,0x959d,0x959e,0x959f,0x95a0,0x95a1,0x95a2,0x95a3,0x95a4,0x95a5,0x95a6,0x95a7, \
    0x95a8,0x95a9,0x95aa,0x95ab,0x95ac,0x95ad,0x95ae,0x95af,0x95b0,0x95b1,0x95b2,0x95b3, \
    0x95b4,0x95b5,0x95b6,0x95b7,0x95b8,0x95b9,0x9710,0x9711,0x9712,0x9713,0x9714,0x9715, \
    0x9716,0x9717,0x9718,0x9719,0x971a,0x971b,0x971c,0x971d,0x971e,0x971f,0x9720,0x9721, \
    0x9722,0x9723,0x9724,0x9725,0x9726,0x9727,0x9728,0x9729,0x972a,0x972b,0x972c,0x972d, \
    0x972e,0x972f,0x9730,0x9731,0x9732,0x9733,0x9734,0x9735,0x9736,0x9737,0x9738,0x9739, \
    0x9750,0x9751,0x9752,0x9753,0x9754,0x9755,0x9756,0x9757,0x9758,0x9759,0x975a,0x975b, \
    0x975c,0x975d,0x975e,0x975f,0x9760,0x9761,0x9762,0x9763,0x9764,0x9765,0x9766,0x9767, \
    0x9768,0x9769,0x976a,0x976b,0x976c,0x976d,0x976e,0x976f,0x9770,0x9771,0x9772,0x9773, \
    0x9774,0x9775,0x9776,0x9777,0x9778,0x9779,0x9790,0x9791,0x9792,0x9793,0x9794,0x9795, \
    0x9796,0x9797,0x9798,0x9799,0x979a,0x979b,0x979c,0x979d,0x979e,0x979f,0x97a0,0x97a1, \
    0x97a2,0x97a3,0x97a4,0x97a5,0x97a6,0x97a7,0x97a8,0x97a9,0x97aa,0x97ab,0x97ac,0x97ad, \
    0x97ae,0x97af,0x97b0,0x97b1,0x97b2,0x97b3,0x97b4,0x97b5,0x97b6,0x97b7,0x97b8,0x97b9, \
    0x9910,0x9911,0x9912,0x9913,0x9914,0x9915,0x9916,0x9917,0x9918,0x9919,0x991a,0x991b, \
    0x991c,0x991d,0x991e,0x991f,0x9920,0x9921,0x9922,0x9923,0x9924,0x9925,0x9926,0x9927, \
    0x9928,0x9929,0x992a,0x992b,0x992c,0x992d,0x992e,0x992f,0x9930,0x9931,0x9932,0x9933, \
    0x9934,0x9935,0x9936,0x9937,0x9938,0x9939,0x9950,0x9951,0x9952,0x9953,0x9954,0x9955, \
    0x9956,0x9957,0x9958,0x9959,0x995a,0x995b,0x995c,0x995d,0x995e,0x995f,0x9960,0x9961, \
    0x9962,0x9963,0x9964,0x9965,0x9966,0x9967,0x9968,0x9969,0x996a,0x996b,0x996c,0x996d, \
    0x996e,0x996f,0x9970,0x9971,0x9972,0x9973,0x9974,0x9975,0x9976,0x9977,0x9978,0x9979, \
    0x9990,0x9991,0x9992,0x9993,0x9994,0x9995,0x9996,0x9997,0x9998,0x9999,0x999a,0x999b, \
    0x999c,0x999d,0x999e,0x999f,0x99a0,0x99a1,0x99a2,0x99a3,0x99a4,0x99a5,0x99a6,0x99a7, \
    0x99a8,0x99a9,0x99aa,0x99ab,0x99ac,0x99ad,0x99ae,0x99af,0x99b0,0x99b1,0x99b2,0x99b3, \
    0x99b4,0x99b5,0x99b6,0x99b7,0x99b8,0x99b9,0x9b10,0x9b11,0x9b12,0x9b13,0x9b14,0x9b15, \
    0x9b16,0x9b17,0x9b18,0x9b19,0x9b1a,0x9b1b,0x9b1c,0x9b1d,0x9b1e,0x9b1f,0x9b20,0x9b21, \
    0x9b22,0x9b23,0x9b24,0x9b25,0x9b26,0x9b27,0x9b28,0x9b29,0x9b2a,0x9b2b,0x9b2c,0x9b2d, \
    0x9b2e,0x9b2f,0x9b30,0x9b31,0x9b32,0x9b33,0x9b34,0x9b35,0x9b36,0x9b37,0x9b38,0x9b39, \
    0x9b50,0x9b51,0x9b52,0x9b53,0x9b54,0x9b55,0x9b56,0x9b57,0x9b58,0x9b59,0x9b5a,0x9b5b, \
    0x9b5c,0x9b5d,0x9b5e,0x9b5f,0x9b60,0x9b61,0x9b62,0x9b63,0x9b64,0x9b65,0x9b66,0x9b67, \
    0x9b68,0x9b69,0x9b6a,0x9b6b,0x9b6c,0x9b6d,0x9b6e,0x9b6f,0x9b70,0x9b71,0x9b72,0x9b73, \
    0x9b74,0x9b75,0x9b76,0x9b77,0x9b78,0x9b79,0x9b90,0x9b91,0x9b92,0x9b93,0x9b94,0x9b95, \
    0x9b96,0x9b97,0x9b98,0x9b99,0x9b9a,0x9b9b,0x9b9c,0x9b9d,0x9b9e,0x9b9f,0x9ba0,0x9ba1, \
    0x9ba2,0x9ba3,0x9ba4,0x9ba5,0x9ba6,0x9ba7,0x9ba8,0x9ba9,0x9baa,0x9bab,0x9bac,0x9bad, \
    0x9bae,0x9baf,0x9bb0,0x9bb1,0x9bb2,0x9bb3,0x9bb4,0x9bb5,0x9bb6,0x9bb7,0x9bb8,0x9bb9, \
    0x9d10,0x9d11,0x9d12,0x9d13,0x9d14,0x9d15,0x9d16,0x9d17,0x9d18,0x9d19,0x9d1a,0x9d1b, \
    0x9d1c,0x9d1d,0x9d1e,0x9d1f,0x9d20,0x9d21,0x9d22,0x9d23,0x9d24,0x9d25,0x9d26,0x9d27, \
    0x9d28,0x9d29,0x9d2a,0x9d2b,0x9d2c,0x9d2d,0x9d2e,0x9d2f,0x9d30,0x9d31,0x9d32,0x9d33, \
    0x9d34,0x9d35,0x9d36,0x9d37,0x9d38,0x9d39,0x9d50,0x9d51,0x9d52,0x9d53,0x9d54,0x9d55, \
    0x9d56,0x9d57,0x9d58,0x9d59,0x9d5a,0x9d5b,0x9d5c,0x9d5d,0x9d5e,0x9d5f,0x9d60,0x9d61, \
    0x9d62,0x9d63,0x9d64,0x9d65,0x9d66,0x9d67,0x9d68,0x9d69,0x9d6a,0x9d6b,0x9d6c,0x9d6d, \
    0x9d6e,0x9d6f,0x9d70,0x9d71,0x9d72,0x9d73,0x9d74,0x9d75,0x9d76,0x9d77,0x9d78,0x9d79, \
    0x9d90,0x9d91,0x9d92,0x9d93,0x9d94,0x9d95,0x9d96,0x9d97,0x9d98,0x9d99,0x9d9a,0x9d9b, \
    0x9d9c,0x9d9d,0x9d9e,0x9d9f,0x9da0,0x9da1,0x9da2,0x9da3,0x9da4,0x9da5,0x9da6,0x9da7, \
    0x9da8,0x9da9,0x9daa,0x9dab,0x9dac,0x9dad,0x9dae,0x9daf,0x9db0,0x9db1,0x9db2,0x9db3, \
    0x9db4,0x9db5,0x9db6,0x9db7,0x9db8,0x9db9,0x9f10,0x9f11,0x9f12,0x9f13,0x9f14,0x9f15, \
    0x9f16,0x9f17,0x9f18,0x9f19,0x9f1a,0x9f1b,0x9f1c,0x9f1d,0x9f1e,0x9f1f,0x9f20,0x9f21, \
    0x9f22,0x9f23,0x9f24,0x9f25,0x9f26,0x9f27,0x9f28,0x9f29,0x9f2a,0x9f2b,0x9f2c,0x9f2d, \
    0x9f2e,0x9f2f,0x9f30,0x9f31,0x9f32,0x9f33,0x9f34,0x9f35,0x9f36,0x9f37,0x9f38,0x9f39, \
    0x9f50,0x9f51,0x9f52,0x9f53,0x9f54,0x9f55,0x9f56,0x9f57,0x9f58,0x9f59,0x9f5a,0x9f5b, \
    0x9f5c,0x9f5d,0x9f5e,0x9f5f,0x9f60,0x9f61,0x9f62,0x9f63,0x9f64,0x9f65,0x9f66,0x9f67, \
    0x9f68,0x9f69,0x9f6a,0x9f6b,0x9f6c,0x9f6d,0x9f6e,0x9f6f,0x9f70,0x9f71,0x9f72,0x9f73, \
    0x9f74,0x9f75,0x9f76,0x9f77,0x9f78,0x9f79,0x9f90,0x9f91,0x9f92,0x9f93,0x9f94,0x9f95, \
    0x9f96,0x9f97,0x9f98,0x9f99,0x9f9a,0x9f9b,0x9f9c,0x9f9d,0x9f9e,0x9f9f,0x9fa0,0x9fa1, \
    0x9fa2,0x9fa3,0x9fa4,0x9fa5,0x9fa6,0x9fa7,0x9fa8,0x9fa9,0x9faa,0x9fab,0x9fac,0x9fad, \
    0x9fae,0x9faf,0x9fb0,0x9fb1,0x9fb2,0x9fb3,0x9fb4,0x9fb5,0x9fb6,0x9fb7,0x9fb8,0x9fb9, \
    0xd110,0xd111,0xd112,0xd113,0xd114,0xd115,0xd116,0xd117,0xd118,0xd119,0xd11a,0xd11b, \
    0xd11c,0xd11d,0xd11e,0xd11f,0xd120,0xd121,0xd122,0xd123,0xd124,0xd125,0xd126,0xd127, \
    0xd128,0xd129,0xd12a,0xd12b,0xd12c,0xd12d,0xd12e,0xd12f,0xd130,0xd131,0xd132,0xd133, \
    0xd134,0xd135,0xd136,0xd137,0xd138,0xd139,0xd150,0xd151,0xd152,0xd153,0xd154,0xd155, \
    0xd156,0xd157,0xd160,0xd161,0xd162,0xd163,0xd164,0xd165,0xd166,0xd167,0xd168,0xd169, \
    0xd16a,0xd16b,0xd16c,0xd16d,0xd16e,0xd16f,0xd170,0xd171,0xd172,0xd173,0xd174,0xd175, \
    0xd176,0xd177,0xd178,0xd179,0xd190,0xd191,0xd192,0xd193,0xd194,0xd195,0xd196,0xd197, \
    0xd198,0xd199,0xd19a,0xd19b,0xd19c,0xd19d,0xd19e,0xd19f,0xd1a0,0xd1a1,0xd1a2,0xd1a3, \
    0xd1a4,0xd1a5,0xd1a6,0xd1a7,0xd1a8,0xd1a9,0xd1aa,0xd1ab,0xd1ac,0xd1ad,0xd1ae,0xd1af, \
    0xd1b0,0xd1b1,0xd1b2,0xd1b3,0xd1b4,0xd1b5,0xd1b6,0xd1b7,0xd1b8,0xd1b9,0xd310,0xd311, \
    0xd312,0xd313,0xd314,0xd315,0xd316,0xd317,0xd318,0xd319,0xd31a,0xd31b,0xd31c,0xd31d, \
    0xd31e,0xd31f,0xd320,0xd321,0xd322,0xd323,0xd324,0xd325,0xd326,0xd327,0xd328,0xd329, \
    0xd32a,0xd32b,0xd32c,0xd32d,0xd32e,0xd32f,0xd330,0xd331,0xd332,0xd333,0xd334,0xd335, \
    0xd336,0xd337,0xd338,0xd339,0xd350,0xd351,0xd352,0xd353,0xd354,0xd355,0xd356,0xd357, \
    0xd360,0xd361,0xd362,0xd363,0xd364,0xd365,0xd366,0xd367,0xd368,0xd369,0xd36a,0xd36b, \
    0xd36c,0xd36d,0xd36e,0xd36f,0xd370,0xd371,0xd372,0xd373,0xd374,0xd375,0xd376,0xd377, \
    0xd378,0xd379,0xd390,0xd391,0xd392,0xd393,0xd394,0xd395,0xd396,0xd397,0xd398,0xd399, \
    0xd39a,0xd39b,0xd39c,0xd39d,0xd39e,0xd39f,0xd3a0,0xd3a1,0xd3a2,0xd3a3,0xd3a4,0xd3a5, \
    0xd3a6,0xd3a7,0xd3a8,0xd3a9,0xd3aa,0xd3ab,0xd3ac,0xd3ad,0xd3ae,0xd3af,0xd3b0,0xd3b1, \
    0xd3b2,0xd3b3,0xd3b4,0xd3b5,0xd3b6,0xd3b7,0xd3b8,0xd3b9,0xd510,0xd511,0xd512,0xd513, \
    0xd514,0xd515,0xd516,0xd517,0xd518,0xd519,0xd51a,0xd51b,0xd51c,0xd51d,0xd51e,0xd51f, \
    0xd520,0xd521,0xd522,0xd523,0xd524,0xd525,0xd526,0xd527,0xd528,0xd529,0xd52a,0xd52b, \
    0xd52c,0xd52d,0xd52e,0xd52f,0xd530,0xd531,0xd532,0xd533,0xd534,0xd535,0xd536,0xd537, \
    0xd538,0xd539,0xd550,0xd551,0xd552,0xd553,0xd554,0xd555,0xd556,0xd557,0xd560,0xd561, \
    0xd562,0xd563,0xd564,0xd565,0xd566,0xd567,0xd568,0xd569,0xd56a,0xd56b,0xd56c,0xd56d, \
    0xd56e,0xd56f,0xd570,0xd571,0xd572,0xd573,0xd574,0xd575,0xd576,0xd577,0xd578,0xd579, \
    0xd590,0xd591,0xd592,0xd593,0xd594,0xd595,0xd596,0xd597,0xd598,0xd599,0xd59a,0xd59b, \
    0xd59c,0xd59d,0xd59e,0xd59f,0xd5a0,0xd5a1,0xd5a2,0xd5a3,0xd5a4,0xd5a5,0xd5a6,0xd5a7, \
    0xd5a8,0xd5a9,0xd5aa,0xd5ab,0xd5ac,0xd5ad,0xd5ae,0xd5af,0xd5b0,0xd5b1,0xd5b2,0xd5b3, \
    0xd5b4,0xd5b5,0xd5b6,0xd5b7,0xd5b8,0xd5b9,0xd710,0xd711,0xd712,0xd713,0xd714,0xd715, \
    0xd716,0xd717,0xd718,0xd719,0xd71a,0xd71b,0xd71c,0xd71d,0xd71e,0xd71f,0xd720,0xd721, \
    0xd722,0xd723,0xd724,0xd725,0xd726,0xd727,0xd728,0xd729,0xd72a,0xd72b,0xd72c,0xd72d, \
    0xd72e,0xd72f,0xd730,0xd731,0xd732,0xd733,0xd734,0xd735,0xd736,0xd737,0xd738,0xd739, \
    0xd750,0xd751,0xd752,0xd753,0xd754,0xd755,0xd756,0xd757,0xd760,0xd761,0xd762,0xd763, \
    0xd764,0xd765,0xd766,0xd767,0xd768,0xd769,0xd76a,0xd76b,0xd76c,0xd76d,0xd76e,0xd76f, \
    0xd770,0xd771,0xd772,0xd773,0xd774,0xd775,0xd776,0xd777,0xd778,0xd779,0xd790,0xd791, \
    0xd792,0xd793,0xd794,0xd795,0xd796,0xd797,0xd798,0xd799,0xd79a,0xd79b,0xd79c,0xd79d, \
    0xd79e,0xd79f,0xd7a0,0xd7a1,0xd7a2,0xd7a3,0xd7a4,0xd7a5,0xd7a6,0xd7a7,0xd7a8,0xd7a9, \
    0xd7aa,0xd7ab,0xd7ac,0xd7ad,0xd7ae,0xd7af,0xd7b0,0xd7b1,0xd7b2,0xd7b3,0xd7b4,0xd7b5, \
    0xd7b6,0xd7b7,0xd7b8,0xd7b9,0xd910,0xd911,0xd912,0xd913,0xd914,0xd915,0xd916,0xd917, \
    0xd918,0xd919,0xd91a,0xd91b,0xd91c,0xd91d,0xd91e,0xd91f,0xd920,0xd921,0xd922,0xd923, \
    0xd924,0xd925,0xd926,0xd927,0xd928,0xd929,0xd92a,0xd92b,0xd92c,0xd92d,0xd92e,0xd92f, \
    0xd930,0xd931,0xd932,0xd933,0xd934,0xd935,0xd936,0xd937,0xd938,0xd939,0xd950,0xd951, \
    0xd952,0xd953,0xd954,0xd955,0xd956,0xd957,0xd960,0xd961,0xd962,0xd963,0xd964,0xd965, \
    0xd966,0xd967,0xd968,0xd969,0xd96a,0xd96b,0xd96c,0xd96d,0xd96e,0xd96f,0xd970,0xd971, \
    0xd972,0xd973,0xd974,0xd975,0xd976,0xd977,0xd978,0xd979,0xd990,0xd991,0xd992,0xd993, \
    0xd994,0xd995,0xd996,0xd997,0xd998,0xd999,0xd99a,0xd99b,0xd99c,0xd99d,0xd99e,0xd99f, \
    0xd9a0,0xd9a1,0xd9a2,0xd9a3,0xd9a4,0xd9a5,0xd9a6,0xd9a7,0xd9a8,0xd9a9,0xd9aa,0xd9ab, \
    0xd9ac,0xd9ad,0xd9ae,0xd9af,0xd9b0,0xd9b1,0xd9b2,0xd9b3,0xd9b4,0xd9b5,0xd9b6,0xd9b7, \
    0xd9b8,0xd9b9,0xdb10,0xdb11,0xdb12,0xdb13,0xdb14,0xdb15,0xdb16,0xdb17,0xdb18,0xdb19, \
    0xdb1a,0xdb1b,0xdb1c,0xdb1d,0xdb1e,0xdb1f,0xdb20,0xdb21,0xdb22,0xdb23,0xdb24,0xdb25, \
    0xdb26,0xdb27,0xdb28,0xdb29,0xdb2a,0xdb2b,0xdb2c,0xdb2d,0xdb2e,0xdb2f,0xdb30,0xdb31, \
    0xdb32,0xdb33,0xdb34,0xdb35,0xdb36,0xdb37,0xdb38,0xdb39,0xdb50,0xdb51,0xdb52,0xdb53, \
    0xdb54,0xdb55,0xdb56,0xdb57,0xdb60,0xdb61,0xdb62,0xdb63,0xdb64,0xdb65,0xdb66,0xdb67, \
    0xdb68,0xdb69,0xdb6a,0xdb6b,0xdb6c,0xdb6d,0xdb6e,0xdb6f,0xdb70,0xdb71,0xdb72,0xdb73, \
    0xdb74,0xdb75,0xdb76,0xdb77,0xdb78,0xdb79,0xdb90,0xdb91,0xdb92,0xdb93,0xdb94,0xdb95, \
    0xdb96,0xdb97,0xdb98,0xdb99,0xdb9a,0xdb9b,0xdb9c,0xdb9d,0xdb9e,0xdb9f,0xdba0,0xdba1, \
    0xdba2,0xdba3,0xdba4,0xdba5,0xdba6,0xdba7,0xdba8,0xdba9,0xdbaa,0xdbab,0xdbac,0xdbad, \
    0xdbae,0xdbaf,0xdbb0,0xdbb1,0xdbb2,0xdbb3,0xdbb4,0xdbb5,0xdbb6,0xdbb7,0xdbb8,0xdbb9, \
    0xdd10,0xdd11,0xdd12,0xdd13,0xdd14,0xdd15,0xdd16,0xdd17,0xdd18,0xdd19,0xdd1a,0xdd1b, \
    0xdd1c,0xdd1d,0xdd1e,0xdd1f,0xdd20,0xdd21,0xdd22,0xdd23,0xdd24,0xdd25,0xdd26,0xdd27, \
    0xdd28,0xdd29,0xdd2a,0xdd2b,0xdd2c,0xdd2d,0xdd2e,0xdd2f,0xdd30,0xdd31,0xdd32,0xdd33, \
    0xdd34,0xdd35,0xdd36,0xdd37,0xdd38,0xdd39,0xdd50,0xdd51,0xdd52,0xdd53,0xdd54,0xdd55, \
    0xdd56,0xdd57,0xdd60,0xdd61,0xdd62,0xdd63,0xdd64,0xdd65,0xdd66,0xdd67,0xdd68,0xdd69, \
    0xdd6a,0xdd6b,0xdd6c,0xdd6d,0xdd6e,0xdd6f,0xdd70,0xdd71,0xdd72,0xdd73,0xdd74,0xdd75, \
    0xdd76,0xdd77,0xdd78,0xdd79,0xdd90,0xdd91,0xdd92,0xdd93,0xdd94,0xdd95,0xdd96,0xdd97, \
    0xdd98,0xdd99,0xdd9a,0xdd9b,0xdd9c,0xdd9d,0xdd9e,0xdd9f,0xdda0,0xdda1,0xdda2,0xdda3, \
    0xdda4,0xdda5,0xdda6,0xdda7,0xdda8,0xdda9,0xddaa,0xddab,0xddac,0xddad,0xddae,0xddaf, \
    0xddb0,0xddb1,0xddb2,0xddb3,0xddb4,0xddb5,0xddb6,0xddb7,0xddb8,0xddb9,0xdf10,0xdf11, \
    0xdf12,0xdf13,0xdf14,0xdf15,0xdf16,0xdf17,0xdf18,0xdf19,0xdf1a,0xdf1b,0xdf1c,0xdf1d, \
    0xdf1e,0xdf1f,0xdf20,0xdf21,0xdf22,0xdf23,0xdf24,0xdf25,0xdf26,0xdf27,0xdf28,0xdf29, \
    0xdf2a,0xdf2b,0xdf2c,0xdf2d,0xdf2e,0xdf2f,0xdf30,0xdf31,0xdf32,0xdf33,0xdf34,0xdf35, \
    0xdf36,0xdf37,0xdf38,0xdf39,0xdf50,0xdf51,0xdf52,0xdf53,0xdf54,0xdf55,0xdf56,0xdf57, \
    0xdf60,0xdf61,0xdf62,0xdf63,0xdf64,0xdf65,0xdf66,0xdf67,0xdf68,0xdf69,0xdf6a,0xdf6b, \
    0xdf6c,0xdf6d,0xdf6e,0xdf6f,0xdf70,0xdf71,0xdf72,0xdf73,0xdf74,0xdf75,0xdf76,0xdf77, \
    0xdf78,0xdf79,0xdf90,0xdf91,0xdf92,0xdf93,0xdf94,0xdf95,0xdf96,0xdf97,0xdf98,0xdf99, \
    0xdf9a,0xdf9b,0xdf9c,0xdf9d,0xdf9e,0xdf9f,0xdfa0,0xdfa1,0xdfa2,0xdfa3,0xdfa4,0xdfa5, \
    0xdfa6,0xdfa7,0xdfa8,0xdfa9,0xdfaa,0xdfab,0xdfac,0xdfad,0xdfae,0xdfaf,0xdfb0,0xdfb1, \
    0xdfb2,0xdfb3,0xdfb4,0xdfb5,0xdfb6,0xdfb7,0xdfb8,0xdfb9
static const unsigned jw_declared_delta_count[4] = {0u, 1952u, 1952u, 1952u};
static const uint16_t jw_declared_delta_words[4][JW_DECLARED_DELTA_MAX] = {
    {0},
    {JW_DELTA_WORDS},
    {JW_DELTA_WORDS},
    {JW_DELTA_WORDS},
};

typedef struct { uint16_t word; jw_opcode_class expected; const char *cite; } spot;
#define L JW_CLASS_LEGAL
#define P JW_CLASS_PRIVILEGED
#define X JW_CLASS_ILLEGAL
#define LA JW_CLASS_LINE_A
#define LF JW_CLASS_LINE_F

/* Authored from the manual pages named in each row (PRM = M68000PRM), not by
 * running the rules. */
static const spot spots[] = {
    {0x4e71, L, "NOP, PRM 4-147"},
    {0x4afc, X, "ILLEGAL traps as an illegal word, PRM 4-107"},
    {0x4e72, P, "STOP, PRM 6-85"},
    {0x4e73, P, "RTE, PRM 6-84"},
    {0x4e70, P, "RESET, PRM 6-83"},
    {0x4e60, P, "MOVE An,USP, PRM 6-21"},
    {0x4e68, P, "MOVE USP,An, PRM 6-21"},
    {0x4e6f, P, "MOVE USP,A7, PRM 6-21"},
    {0x007c, P, "ORI to SR, PRM 6-27"},
    {0x027c, P, "ANDI to SR, PRM 6-2"},
    {0x0a7c, P, "EORI to SR, PRM 6-10"},
    {0x003c, L, "ORI to CCR, PRM 4-153"},
    {0x023c, L, "ANDI to CCR, PRM 4-20"},
    {0x0a3c, L, "EORI to CCR, PRM 4-104"},
    {0x46c0, P, "MOVE D0,SR, PRM 6-19"},
    {0x46fc, P, "MOVE #imm,SR, data modes include immediate, PRM 6-19"},
    {0x46c8, X, "MOVE A0,SR, address register is not a data mode, PRM 6-19"},
    {0x40c0, L, "MOVE SR,D0 is not privileged on the MC68000, PRM 4-125"},
    {0x40c8, X, "MOVE SR,A0, destination must be data alterable, PRM 4-125"},
    {0x42c0, X, "MOVE CCR,D0 exists only on MC68010 and later, PRM 4-122"},
    {0x44c0, L, "MOVE D0,CCR, PRM 4-123"},
    {0x44fc, L, "MOVE #imm,CCR, PRM 4-123"},
    {0x4e7a, X, "MOVEC, MC68010 and later, PRM 6-22"},
    {0x4e7b, X, "MOVEC, MC68010 and later, PRM 6-22"},
    {0x0e10, X, "MOVES, MC68010 and later, PRM 6-24"},
    {0x4e74, X, "RTD, MC68010 and later, PRM 4-166"},
    {0x4848, X, "BKPT, MC68010 and later, PRM 4-53"},
    {0x4e40, L, "TRAP #0, PRM 4-188"},
    {0x4e4f, L, "TRAP #15, PRM 4-188"},
    {0x4e76, L, "TRAPV, PRM 4-191"},
    {0x4e75, L, "RTS, PRM 4-169"},
    {0x4e77, L, "RTR, PRM 4-168"},
    {0x4e50, L, "LINK A0, PRM 4-111"},
    {0x4e58, L, "UNLK A0, PRM 4-194"},
    {0x4808, X, "LINK.L is MC68020 and later; mode 001 is not data alterable for NBCD, PRM 4-111"},
    {0x0108, L, "MOVEP.W (d16,A0),D0, PRM 4-131"},
    {0x01c8, L, "MOVEP.L D0,(d16,A0), PRM 4-131"},
    {0x4880, L, "EXT.W D0, PRM 4-106"},
    {0x48c0, L, "EXT.L D0, PRM 4-106"},
    {0x49c0, X, "EXTB.L D0, MC68020 and later, PRM 4-106"},
    {0x4c00, X, "MULU.L, MC68020 and later, PRM 4-139"},
    {0x4c40, X, "DIVU.L, MC68020 and later, PRM 4-97"},
    {0xe8c0, X, "BFTST group of MC68020 and later, PRM 4-51"},
    {0xe8d0, X, "BFTST (A0), MC68020 and later, PRM 4-51"},
    {0xd100, L, "ADDX.B D0,D0, PRM 4-13"},
    {0xd108, L, "ADDX.B -(A0),-(A0), PRM 4-13"},
    {0xd1c0, L, "ADDA.L D0,A0, PRM 4-7"},
    {0x9100, L, "SUBX.B D0,D0, PRM 4-184"},
    {0xc100, L, "ABCD D0,D0, PRM 4-3"},
    {0xc108, L, "ABCD -(A0),-(A0), PRM 4-3"},
    {0x8100, L, "SBCD D0,D0, PRM 4-171"},
    {0x8140, X, "PACK, MC68020 and later, PRM 4-157"},
    {0x8180, X, "UNPK, MC68020 and later, PRM 4-196"},
    {0xc140, L, "EXG D0,D0, PRM 4-105"},
    {0xc148, L, "EXG A0,A0, PRM 4-105"},
    {0xc188, L, "EXG D0,A0, PRM 4-105"},
    {0xc180, X, "AND D0,D0 is not an encoding: the memory form needs a memory alterable destination, PRM 4-15"},
    {0xb108, L, "CMPM.B (A0)+,(A0)+, PRM 4-81"},
    {0xb100, L, "EOR.B D0,D0, PRM 4-100"},
    {0x1040, X, "MOVEA.B does not exist, PRM 4-119"},
    {0x1048, X, "byte move with an address register operand, PRM 4-116"},
    {0x1208, X, "MOVE.B A0,D1, byte source cannot be an address register, PRM 4-116"},
    {0x3040, L, "MOVEA.W D0,A0, PRM 4-119"},
    {0x2248, L, "MOVEA.L A0,A1, PRM 4-119"},
    {0x1200, L, "MOVE.B D0,D1, PRM 4-116"},
    {0x1e3c, L, "MOVE.B #imm,D7, PRM 4-116"},
    {0x33c0, L, "MOVE.W D0,(xxx).L, PRM 4-116"},
    {0x20bc, L, "MOVE.L #imm,(A0), PRM 4-116"},
    {0x35c0, X, "MOVE.W D0,(d16,PC): PC-relative destinations do not apply, PRM 4-116"},
    {0x39c0, X, "MOVE.W D0,#imm: immediate is not a destination, PRM 4-116"},
    {0x7000, L, "MOVEQ #0,D0, PRM 4-134"},
    {0x7100, X, "MOVEQ with bit 8 set is not an MC68000 encoding, PRM 4-134"},
    {0x50c8, L, "DBT D0,disp (mode 001 of the Scc field is DBcc), PRM 4-90"},
    {0x50fc, X, "Scc #imm is TRAPcc on MC68020 and later, PRM 4-172 and 4-189"},
    {0x51c0, L, "SF D0, PRM 4-172"},
    {0x5008, X, "ADDQ.B #8,A0: no byte on address registers, PRM 4-11"},
    {0x5048, L, "ADDQ.W #8,A0, PRM 4-11"},
    {0x5108, X, "SUBQ.B #8,A0: no byte on address registers, PRM 4-181"},
    {0x503a, X, "ADDQ.B into PC-relative: not alterable, PRM 4-11"},
    {0x6000, L, "BRA, PRM 4-25"},
    {0x61ff, L, "BSR, PRM 4-59"},
    {0x6eff, L, "BGT, PRM 4-25"},
    {0xe000, L, "ASR.B #8,D0, PRM 4-22"},
    {0xe180, L, "ASL.L #8,D0, PRM 4-22"},
    {0xe0d0, L, "ASR.W (A0), PRM 4-22"},
    {0xe0c0, X, "ASR.W D0: the memory form needs a memory alterable operand, PRM 4-22"},
    {0xe1c0, X, "ASL.W D0, same, PRM 4-22"},
    {0x0101, L, "BTST D0,D1, PRM 4-62"},
    {0x013c, L, "BTST D0,#imm: the dynamic test accepts immediate, PRM 4-62"},
    {0x017c, X, "BCHG D0,#imm: not data alterable, PRM 4-28"},
    {0x083c, X, "BTST #n,#imm: the static test does not accept immediate, PRM 4-63"},
    {0x0839, L, "BTST #n,(xxx).L, PRM 4-63"},
    {0x083a, L, "BTST #n,(d16,PC), PRM 4-63"},
    {0x08ba, X, "BCLR #n,(d16,PC): not alterable, PRM 4-31"},
    {0x0c7a, X, "CMPI.W #,(d16,PC): PC-relative does not apply to MC68000, PRM 4-79"},
    {0x0088, X, "ORI.L #,A0: not data alterable, PRM 4-153"},
    {0x0ad0, X, "CAS, MC68020 and later, PRM 4-65"},
    {0x0640, L, "ADDI.W #,D0, PRM 4-9"},
    {0x4100, X, "CHK.L, MC68020 and later, PRM 4-69"},
    {0x4180, L, "CHK.W D0,D0, PRM 4-69"},
    {0x41d0, L, "LEA (A0),A0, PRM 4-110"},
    {0x41c0, X, "LEA D0,A0: not a control mode, PRM 4-110"},
    {0x4ed0, L, "JMP (A0), PRM 4-108"},
    {0x4ed8, X, "JMP (A0)+: not a control mode, PRM 4-108"},
    {0x4eb9, L, "JSR (xxx).L, PRM 4-109"},
    {0x4a48, X, "TST.W A0: address register direct is MC68020 and later, PRM 4-192"},
    {0x4a7a, X, "TST.W (d16,PC): PC-relative does not apply to MC68000, PRM 4-192"},
    {0x4ac0, L, "TAS D0, PRM 4-186"},
    {0x4850, L, "PEA (A0), PRM 4-159"},
    {0x4840, L, "SWAP D0, PRM 4-185"},
    {0x48e7, L, "MOVEM.L regs,-(A7), PRM 4-129"},
    {0x48df, X, "MOVEM.L regs,(A7)+: postincrement is not allowed to memory, PRM 4-129"},
    {0x4cdf, L, "MOVEM.L (A7)+,regs, PRM 4-129"},
    {0x4ce7, X, "MOVEM.L -(A7),regs: predecrement is not allowed from memory, PRM 4-129"},
    {0xc0c0, L, "MULU.W D0,D0, PRM 4-139"},
    {0xc1c0, L, "MULS.W D0,D0, PRM 4-136"},
    {0x80c0, L, "DIVU.W D0,D0, PRM 4-97"},
    {0x81fc, L, "DIVS.W #imm,D0, PRM 4-93"},
    {0x80c8, X, "DIVU.W A0,D0: not a data mode, PRM 4-97"},
    {0xd008, X, "ADD.B A0,D0: no byte on address registers, PRM 4-4"},
    {0xd048, L, "ADD.W A0,D0, PRM 4-4"},
    {0xb008, X, "CMP.B A0,D0, PRM 4-75"},
    {0xb048, L, "CMP.W A0,D0, PRM 4-75"},
    {0xc040, L, "AND.W D0,D0, PRM 4-15"},
    {0xc150, L, "AND.W D0,(A0), PRM 4-15"},
    {0x8000, L, "OR.B D0,D0, PRM 4-150"},
    {0x4200, L, "CLR.B D0, PRM 4-73"},
    {0x4800, L, "NBCD D0, PRM 4-142"},
    {0xa000, LA, "first A-line word, Table 8-2 (8-4)"},
    {0xafff, LA, "last A-line word, Table 8-2 (8-4)"},
    {0xf000, LF, "first F-line word, Table 8-2 (8-4)"},
    {0xffff, LF, "last F-line word, Table 8-2 (8-4)"},
    {0xf200, LF, "coprocessor-interface space is F-line on the MC68000, Table 8-2 (8-4)"},
};
#undef L
#undef P
#undef X
#undef LA
#undef LF
#define SPOTS ((unsigned)(sizeof(spots)/sizeof(spots[0])))

/* Totals over all 65,536 words, derived from the manual rules and then pinned. */
#define COUNT_LEGAL 45740u
#define COUNT_PRIVILEGED 75u
#define COUNT_ILLEGAL 11529u

static unsigned class_counts[JW_CLASS_COUNT];

static int class_mode(void)
{
    unsigned total = 0, i;
    uint32_t word;
    for (i = 0; i < SPOTS; ++i)
        if (jw_classify_opcode(spots[i].word) != spots[i].expected) {
            fprintf(stderr, "class_mismatch: word=%04x expected=%s got=%s (%s)\n",
                    (unsigned)spots[i].word, jw_class_name(spots[i].expected),
                    jw_class_name(jw_classify_opcode(spots[i].word)), spots[i].cite);
            return 1;
        }
    memset(class_counts, 0, sizeof(class_counts));
    for (word = 0; word < 65536u; ++word) ++class_counts[jw_classify_opcode((uint16_t)word)];
    for (i = 0; i < JW_CLASS_COUNT; ++i) total += class_counts[i];
    if (total != 65536u || class_counts[JW_CLASS_LINE_A] != 4096u || class_counts[JW_CLASS_LINE_F] != 4096u) {
        fprintf(stderr, "class_count: total or line classes wrong\n");
        return 1;
    }
    if (class_counts[JW_CLASS_LEGAL] != COUNT_LEGAL || class_counts[JW_CLASS_PRIVILEGED] != COUNT_PRIVILEGED ||
        class_counts[JW_CLASS_ILLEGAL] != COUNT_ILLEGAL) {
        fprintf(stderr, "class_count: pinned counts differ\n");
        return 1;
    }
    return 0;
}

/* ---- Evidence rows ---------------------------------------------------- */

enum { KIND_PAIR, KIND_EXTRA, KIND_LEGACY, KIND_BREADTH };
typedef struct {
    const char *name;
    uint16_t mask, value;
    int kind;
    const pair *from_pair;
    unsigned flags;
} evidence;
#define MAX_EVIDENCE 4096u
static evidence evidence_rows[MAX_EVIDENCE];
static unsigned evidence_count;
static unsigned pending_rows;

static void add_evidence(const char *name, uint16_t mask, uint16_t value, int kind, const pair *from_pair, unsigned flags)
{
    if (flags & FORM_PENDING) { ++pending_rows; return; }
    if (evidence_count < MAX_EVIDENCE) {
        evidence *e = &evidence_rows[evidence_count++];
        e->name = name; e->mask = mask; e->value = value;
        e->kind = kind; e->from_pair = from_pair; e->flags = flags;
    }
}

static void build_evidence(int drop_first_pair, int grow_legacy)
{
    unsigned i;
    evidence_count = 0;
    pending_rows = 0;
    for (i = drop_first_pair ? 1u : 0u; i < PAIRS; ++i)
        add_evidence(pairs[i].name, pairs[i].mask, pairs[i].value, KIND_PAIR, &pairs[i], 0);
    for (i = 0; i < BASELINE_EXTRAS; ++i)
        add_evidence(baseline_extras[i].name, baseline_extras[i].mask, baseline_extras[i].value, KIND_EXTRA, NULL,
                     baseline_extras[i].flags);
    for (i = 0; i < LEGACY_FORMS; ++i)
        add_evidence(legacy_forms[i].name, legacy_forms[i].mask, legacy_forms[i].value, KIND_LEGACY, NULL,
                     legacy_forms[i].flags | FORM_PROFILE1);
    for (i = 0; i < BREADTH_FORMS; ++i)
        add_evidence(breadth_forms[i].name, breadth_forms[i].mask, breadth_forms[i].value, KIND_BREADTH, NULL,
                     breadth_forms[i].flags);
    /* The control row is a legacy row for a word the diagnostic profile faults. */
    if (grow_legacy) add_evidence("control row", 0xffff, 0x4e70, KIND_LEGACY, NULL, FORM_PROFILE1);
}

static int evidence_matches(const evidence *e, uint32_t word)
{
    if (e->from_pair) return pair_matches(e->from_pair, (uint16_t)word);
    return (word & e->mask) == e->value;
}

/* ---- Running every word ------------------------------------------------ */

typedef struct { uint32_t address, length; } region;
static region regions[16];
static unsigned region_count;

static uint32_t area_base(unsigned n) { return 0x2000u + 0x200u * n; }

static void define_regions(void)
{
    unsigned i;
    region_count = 0;
    regions[region_count++] = (region){0x1000u, 16u};
    regions[region_count++] = (region){0u, 16u};
    for (i = 0; i < 7; ++i) regions[region_count++] = (region){area_base(i) - 64u, 128u};
    regions[region_count++] = (region){0x8000u - 128u, 256u};
    /* The user stack and the supervisor stack of the user-mode run of profile 4. */
    regions[region_count++] = (region){0x7000u - 128u, 256u};
    regions[region_count++] = (region){0x9000u - 128u, 256u};
}

/* The state fields that must not change when a word is refused. The fault record
 * is checked separately. */
static int state_same(const jw_state *a, const jw_state *b)
{
    return a->content == b->content && a->load_address == b->load_address &&
        a->payload_bytes == b->payload_bytes && a->entry_address == b->entry_address &&
        a->initial_stack == b->initial_stack && a->pc == b->pc && a->sp == b->sp &&
        a->inactive_sp == b->inactive_sp &&
        a->total_steps == b->total_steps && !memcmp(a->d, b->d, sizeof(a->d)) &&
        !memcmp(a->a, b->a, sizeof(a->a)) && a->sr == b->sr && a->stopped == b->stopped &&
        a->pads[0] == b->pads[0] && a->pads[1] == b->pads[1] &&
        a->retired_instructions == b->retired_instructions &&
        a->interrupt_entries == b->interrupt_entries && a->idle_ticks == b->idle_ticks &&
        a->virtual_ticks == b->virtual_ticks &&
        a->tom.pit0 == b->tom.pit0 && a->tom.pit1 == b->tom.pit1 && a->tom.pending == b->tom.pending &&
        a->tom.enabled == b->tom.enabled && a->tom.priority_restored == b->tom.priority_restored &&
        a->tom.object_pending == b->tom.object_pending && a->tom.object_enabled == b->tom.object_enabled &&
        a->tom.period == b->tom.period && a->tom.countdown == b->tom.countdown &&
        a->video_olp == b->video_olp && a->video_mode == b->video_mode &&
        a->video_phase == b->video_phase && a->video_fields == b->video_fields &&
        a->audio_mode == b->audio_mode && a->audio_divider == b->audio_divider &&
        a->audio_phase == b->audio_phase && a->audio_pairs == b->audio_pairs;
}
static int small_devices_same(const jw_machine *a, const jw_machine *b)
{
    return a->devices.joystick == b->devices.joystick &&
        !memcmp(a->devices.palette, b->devices.palette, sizeof(a->devices.palette)) &&
        !memcmp(a->devices.tx, b->devices.tx, sizeof(a->devices.tx)) &&
        !memcmp(a->devices.shifter, b->devices.shifter, sizeof(a->devices.shifter)) &&
        !memcmp(a->devices.unconsumed, b->devices.unconsumed, sizeof(a->devices.unconsumed)) &&
        a->devices.audio_restart == b->devices.audio_restart &&
        !memcmp(&a->dsp, &b->dsp, sizeof(a->dsp)) &&
        !memcmp(&a->gpu, &b->gpu, sizeof(a->gpu));
}
static int regions_same(const jw_machine *a, const jw_machine *b)
{
    unsigned i;
    for (i = 0; i < region_count; ++i)
        if (memcmp(a->ram + regions[i].address, b->ram + regions[i].address, regions[i].length)) return 0;
    return 1;
}
static void restore_regions(jw_machine *m, const jw_machine *snapshot)
{
    unsigned i;
    for (i = 0; i < region_count; ++i)
        memcpy(m->ram + regions[i].address, snapshot->ram + regions[i].address, regions[i].length);
}

static int checkpoint(uint32_t word)
{
    return (word & 255u) == 0 || (word & 0xfff0) == 0xa000 || (word & 0xfff0) == 0xaff0 ||
           (word & 0xfff0) == 0xf000 || (word & 0xfff0) == 0xfff0;
}

typedef struct {
    uint8_t accepted[65536];
    unsigned retired, other_fault, unsupported, dirty, full_compares;
} profile_result;

static void prepare(jw_machine *m, uint32_t profile)
{
    static const uint16_t zero[1] = {0};
    unsigned i;
    set_up(m, profile, zero, 1, 0x2700);
    for (i = 0; i < 8; ++i) m->state.d[i] = 2u * (i + 1);
    for (i = 0; i < 7; ++i) m->state.a[i] = area_base(i);
    m->state.sp = 0x8000;
    m->state.pc = 0x1000;
}

/* A refused word leaves the machine as it was apart from the fault record: the
 * state fields, the small devices, the watched RAM regions and, at the
 * checkpoint words, the whole machine. Puts the snapshot back as it found it. */
static int refused_unchanged(jw_machine *m, jw_machine *snapshot, jw_machine *before, uint32_t profile,
                             uint32_t word, int full, profile_result *out)
{
    jw_state fault_free = m->state;
    if (m->state.fault_opcode != word || !m->state.fault_opcode_valid || m->state.fault_pc != 0x1000u) {
        fprintf(stderr, "fault_record: profile=%lu word=%04x\n", (unsigned long)profile, (unsigned)word);
        return 1;
    }
    fault_free.fault = snapshot->state.fault; fault_free.fault_pc = snapshot->state.fault_pc;
    fault_free.fault_address = snapshot->state.fault_address;
    fault_free.fault_opcode = snapshot->state.fault_opcode;
    fault_free.fault_opcode_valid = snapshot->state.fault_opcode_valid;
    store(snapshot, 0x1000, 2, word);
    if (!state_same(&fault_free, &snapshot->state) || !small_devices_same(m, snapshot) ||
        !regions_same(m, snapshot)) {
        fprintf(stderr, "unsupported_changed: profile=%lu word=%04x\n", (unsigned long)profile, (unsigned)word);
        return 1;
    }
    if (full) {
        memcpy(before, snapshot, sizeof(*before));
        before->state.fault = m->state.fault; before->state.fault_pc = m->state.fault_pc;
        before->state.fault_address = m->state.fault_address;
        before->state.fault_opcode = m->state.fault_opcode;
        before->state.fault_opcode_valid = m->state.fault_opcode_valid;
        ++out->full_compares;
        if (!same_machine(m, before)) {
            fprintf(stderr, "unsupported_changed: profile=%lu word=%04x (whole machine)\n",
                    (unsigned long)profile, (unsigned)word);
            return 1;
        }
    }
    store(snapshot, 0x1000, 2, 0);
    return 0;
}

/* Returns 0 or a failure marker is printed and 1 returned. */
static int run_profile(jw_machine *m, jw_machine *snapshot, jw_machine *before, uint32_t profile,
                       profile_result *out)
{
    uint32_t word;
    memset(out, 0, sizeof(*out));
    prepare(m, profile);
    memcpy(snapshot, m, sizeof(*snapshot));
    for (word = 0; word < 65536u; ++word) {
        jw_advance_result result;
        int full = checkpoint(word), unsupported;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        store(m, 0x1000, 2, word);
        jw_machine_advance(m, 1, &pressed, &result);
        if (result.status == JW_OK) { unsupported = 0; ++out->retired; }
        else if (result.status == JW_GUEST_FAULT) {
            unsupported = m->state.fault == JW_FAULT_UNSUPPORTED_OPCODE;
            if (unsupported) ++out->unsupported; else ++out->other_fault;
        } else {
            fprintf(stderr, "step_status: profile=%lu word=%04x status=%d\n", (unsigned long)profile,
                    (unsigned)word, (int)result.status);
            return 1;
        }
        out->accepted[word] = unsupported ? 0 : 1;
        if (unsupported && refused_unchanged(m, snapshot, before, profile, word, full, out)) return 1;
        /* Put the machine back for the next word. */
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        restore_regions(m, snapshot);
        if (full) {
            ++out->full_compares;
            if (!same_machine(m, snapshot)) {
                ++out->dirty;
                memcpy(m, snapshot, sizeof(*m));
            }
        }
    }
    return 0;
}


/* ---- Profile 4: guest-visible exceptions ----------------------------------- */

/* Outcome of one word: a vector number, or one of the codes below. */
enum { OUT_RETIRED = -1, OUT_UNSUPPORTED = -2, OUT_OTHER_FAULT = -3 };
static const unsigned p4_vectors[] = {4, 5, 6, 7, 8, 10, 11,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47};
#define P4_VECTORS ((unsigned)(sizeof(p4_vectors)/sizeof(p4_vectors[0])))

/* Every handler address is distinct, even, inside RAM and far from anything a
 * legal word of the run can jump to, so the program counter names the vector. */
static uint32_t p4_handler(unsigned vector) { return 0x5000u + 8u * vector; }

typedef struct {
    int16_t outcome[2][65536];            /* [mode][word]; mode 0 supervisor, 1 user */
    unsigned retired[2], unsupported[2], other_fault[2], dirty[2], full_compares[2];
    unsigned vector_count[2][64];
    uint8_t accepted[65536];              /* legal or privileged, not refused in supervisor mode */
} p4_result;
static p4_result p4;

/* The controls that fail on the class table need only a few words to show it. */
static int p4_subset;
static int p4_in_run(uint32_t word)
{
    static const uint16_t words[] = {0x4afc, 0x4e71, 0xa000, 0xf000, 0x0000, 0xffff};
    unsigned i;
    if (!p4_subset) return 1;
    for (i = 0; i < sizeof(words)/sizeof(words[0]); ++i) if (words[i] == word) return 1;
    return 0;
}
static unsigned p4_modes = 2;             /* a control runs supervisor mode only */
static unsigned p4_line_a_vector = 10;    /* a control expects another number */

static void prepare4(jw_machine *m, unsigned mode)
{
    static const uint16_t zero[1] = {0};
    unsigned i;
    set_up(m, 4, zero, 1, mode ? 0x0000u : 0x2700u);
    for (i = 0; i < 8; ++i) m->state.d[i] = 2u * (i + 1);
    for (i = 0; i < 7; ++i) m->state.a[i] = area_base(i);
    m->state.sp = mode ? 0x7000u : 0x8000u;
    m->state.inactive_sp = mode ? 0x9000u : 0x7000u;
    m->state.pc = 0x1000;
    for (i = 0; i < P4_VECTORS; ++i) store(m, 4u * p4_vectors[i], 4, p4_handler(p4_vectors[i]));
}

/* The vector the machine entered, or -1 if the program counter is at no handler.
 * A found vector must come with its frame on the supervisor stack: the status
 * register as it stood (the condition codes only may differ for the data-
 * dependent vectors) and the program counter (the word's own address for vectors
 * 4, 8, 10 and 11), supervisor mode with T clear, and the other stack pointer
 * holding the user pointer. Returns -2 for a malformed frame. */
static int p4_entered(const jw_machine *m, unsigned mode, uint32_t word)
{
    unsigned i;
    const uint32_t sr = mode ? 0x0000u : 0x2700u;
    /* The operand of a CHK or DIV through A7 may move the stack pointer in use by
     * a word before the frame is pushed: in supervisor mode the frame is
     * therefore pushed there, in user mode on the untouched supervisor stack. */
    const uint32_t supervisor_sp = mode ? 0x9000u : m->state.sp + 6u;
    const uint32_t other_sp = m->state.inactive_sp;
    int vector = -1;
    for (i = 0; i < P4_VECTORS; ++i)
        if (m->state.pc == p4_handler(p4_vectors[i])) vector = (int)p4_vectors[i];
    if (vector < 0) return -1;
    if (m->state.sp > sizeof(m->ram) - 6u) {
        fprintf(stderr, "p4_frame: word=%04x mode=%u vector=%d sp=%x outside RAM\n",
                (unsigned)word, mode, vector, (unsigned)m->state.sp);
        return -2;
    }
    {
        const uint8_t *frame = m->ram + m->state.sp;
        const uint32_t stacked_sr = ((uint32_t)frame[0] << 8) | frame[1];
        const uint32_t stacked_pc = ((uint32_t)frame[2] << 24) | ((uint32_t)frame[3] << 16) |
                                    ((uint32_t)frame[4] << 8) | frame[5];
        const int fixed = vector == 4 || vector == 8 || vector == 10 || vector == 11;
        if ((mode ? m->state.sp != supervisor_sp - 6u : (supervisor_sp < 0x7ffcu || supervisor_sp > 0x8004u)) ||
            other_sp < 0x6ffcu || other_sp > 0x7004u || (!mode && other_sp != 0x7000u) ||
            m->state.sr != (stacked_sr | 0x2000u) || (m->state.sr & 0x8000u) || m->state.stopped) {
            fprintf(stderr, "p4_frame: word=%04x mode=%u vector=%d sp=%x sr=%x\n", (unsigned)word, mode, vector,
                    (unsigned)m->state.sp, (unsigned)m->state.sr);
            return -2;
        }
        if (fixed ? (stacked_sr != sr || stacked_pc != 0x1000u)
                  : ((stacked_sr & ~0x1fu) != (sr & ~0x1fu) || stacked_pc <= 0x1000u || stacked_pc > 0x1010u)) {
            fprintf(stderr, "p4_frame: word=%04x mode=%u vector=%d stacked sr=%x pc=%x\n", (unsigned)word, mode,
                    vector, (unsigned)stacked_sr, (unsigned)stacked_pc);
            return -2;
        }
    }
    return vector;
}

static int run_mode4(jw_machine *m, jw_machine *snapshot, jw_machine *before, unsigned mode)
{
    uint32_t word;
    profile_result scratch;
    memset(&scratch, 0, sizeof(scratch));
    prepare4(m, mode);
    memcpy(snapshot, m, sizeof(*snapshot));
    for (word = 0; word < 65536u; ++word) {
        jw_advance_result result;
        const int full = checkpoint(word);
        int16_t outcome;
        if (!p4_in_run(word)) continue;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        store(m, 0x1000, 2, word);
        jw_machine_advance(m, 1, &pressed, &result);
        if (result.status == JW_OK) {
            const int vector = p4_entered(m, mode, word);
            if (vector == -2) return 1;
            if (vector >= 0 && result.retired_instructions != 1) { fprintf(stderr, "p4_frame: word=%04x not one step\n", (unsigned)word); return 1; }
            outcome = (int16_t)(vector >= 0 ? vector : OUT_RETIRED);
            if (vector >= 0) ++p4.vector_count[mode][vector]; else ++p4.retired[mode];
        } else if (result.status == JW_GUEST_FAULT) {
            if (m->state.fault == JW_FAULT_UNSUPPORTED_OPCODE) {
                outcome = OUT_UNSUPPORTED; ++p4.unsupported[mode];
                if (refused_unchanged(m, snapshot, before, 4, word, full, &scratch)) return 1;
                p4.full_compares[mode] += full ? 1u : 0u;
            } else { outcome = OUT_OTHER_FAULT; ++p4.other_fault[mode]; }
        } else {
            fprintf(stderr, "step_status: profile=4 word=%04x status=%d\n", (unsigned)word, (int)result.status);
            return 1;
        }
        p4.outcome[mode][word] = outcome;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        restore_regions(m, snapshot);
        if (full) {
            if (!same_machine(m, snapshot)) { ++p4.dirty[mode]; memcpy(m, snapshot, sizeof(*m)); }
        }
    }
    return 0;
}

/* The outcome of every word against the class table. Marker: p4_class_mismatch. */
static int p4_check_classes(void)
{
    uint32_t word;
    unsigned mode, user_privileged = 0, illegal = 0, line_a = 0, line_f = 0;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        if (!p4_in_run(word)) continue;
        for (mode = 0; mode < p4_modes; ++mode) {
            const int o = p4.outcome[mode][word];
            int expected = -100;             /* a vector, or -100 for the free cases */
            if (c == JW_CLASS_ILLEGAL) expected = 4;
            else if (c == JW_CLASS_LINE_A) expected = (int)p4_line_a_vector;
            else if (c == JW_CLASS_LINE_F) expected = 11;
            else if (c == JW_CLASS_PRIVILEGED && mode == 1) expected = 8;
            if (expected != -100) {
                if (o != expected) {
                    fprintf(stderr, "p4_class_mismatch: word=%04x class=%s mode=%u expected vector %d got %d\n",
                            (unsigned)word, jw_class_name(c), mode, expected, o);
                    return 1;
                }
            } else if (c == JW_CLASS_PRIVILEGED) {
                if (o != OUT_RETIRED && o != OUT_UNSUPPORTED) {
                    fprintf(stderr, "p4_class_mismatch: word=%04x privileged in supervisor mode got %d\n", (unsigned)word, o);
                    return 1;
                }
            } else if (o == 4 || o == 8 || o == 10 || o == 11) {
                fprintf(stderr, "p4_class_mismatch: word=%04x legal word raised vector %d in mode %u\n", (unsigned)word, o, mode);
                return 1;
            }
        }
        /* A legal word that is not implemented is refused the same way in both modes. */
        if (p4_modes == 2 && c == JW_CLASS_LEGAL && (p4.outcome[0][word] == OUT_UNSUPPORTED) != (p4.outcome[1][word] == OUT_UNSUPPORTED)) {
            fprintf(stderr, "p4_class_mismatch: word=%04x refused in one mode only\n", (unsigned)word);
            return 1;
        }
        illegal += c == JW_CLASS_ILLEGAL; line_a += c == JW_CLASS_LINE_A; line_f += c == JW_CLASS_LINE_F;
        user_privileged += p4_modes == 2 && c == JW_CLASS_PRIVILEGED && p4.outcome[1][word] == 8;
    }
    printf("p4 vectors: illegal=%u->4 line-A=%u->%u line-F=%u->11 privileged_in_user_mode=%u->8 (both modes)\n",
           illegal, line_a, p4_line_a_vector, line_f, user_privileged);
    return 0;
}

static int p4_row_matches(const breadth_form *row, uint32_t word) { return (word & row->mask) == row->value; }

/* Words profile 4 accepts beyond profile 2 and the rows that cover them. The
 * rows of p4_added_rows hold exactly the added words; p4_class_rows hold the
 * words the exception classes change or refuse, and never an added word. */
static int p4_check_evidence(const uint8_t *accepted2, int drop_first_row, int drop_class_row,
                             unsigned *added_out, unsigned *accepted4_out)
{
    uint32_t word;
    unsigned i, added = 0, accepted4 = 0, class_first = drop_class_row ? 1u : 0u;
    static unsigned row_hits[64], class_hits[16];
    memset(row_hits, 0, sizeof(row_hits));
    memset(class_hits, 0, sizeof(class_hits));
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        const int is_added = p4.accepted[word] && !accepted2[word];
        unsigned matches = 0, class_matches = 0;
        accepted4 += p4.accepted[word];
        if (accepted2[word] && !p4.accepted[word]) {
            fprintf(stderr, "p4_lost_word: word=%04x accepted by profile 2 but not by profile 4\n", (unsigned)word);
            return 1;
        }
        for (i = drop_first_row ? 1u : 0u; i < P4_ADDED_ROWS; ++i)
            if (p4_row_matches(&p4_added_rows[i], word)) {
                ++matches;
                if (is_added) ++row_hits[i];
                else if (accepted2[word]) {
                    fprintf(stderr, "p4_row_overlaps_profile2: %s matches word %04x\n", p4_added_rows[i].name, (unsigned)word);
                    return 1;
                }
            }
        for (i = class_first; i < P4_CLASS_ROWS; ++i)
            if (p4_row_matches(&p4_class_rows[i], word)) {
                ++class_matches;
                ++class_hits[i];
                if (is_added) {
                    fprintf(stderr, "p4_class_row_overlaps_added: %s matches word %04x\n", p4_class_rows[i].name, (unsigned)word);
                    return 1;
                }
            }
        if (is_added) {
            ++added;
            if (!matches) {
                fprintf(stderr, "accepted_uncovered: word=%04x (%s) has no profile 4 evidence row\n", (unsigned)word,
                        jw_classify_mnemonic((uint16_t)word));
                return 1;
            }
            if (matches > 1) {
                fprintf(stderr, "p4_row_overlap: word=%04x matches %u rows\n", (unsigned)word, matches);
                return 1;
            }
        }
        /* Every word an exception class changes needs a class row: line-A and
         * line-F words, every privileged word that is not an added form, and
         * TRAPV, whose V-set case is the one legal word that raises vector 7
         * outside the added forms. */
        if (!class_matches && (c == JW_CLASS_LINE_A || c == JW_CLASS_LINE_F ||
                               (c == JW_CLASS_PRIVILEGED && !is_added) || word == 0x4e76u)) {
            fprintf(stderr, "p4_class_uncovered: word=%04x (%s) has no class row\n", (unsigned)word,
                    jw_classify_mnemonic((uint16_t)word));
            return 1;
        }
    }
    for (i = drop_first_row ? 1u : 0u; i < P4_ADDED_ROWS; ++i)
        if (!row_hits[i]) {
            fprintf(stderr, "dead_row: %s (%04x/%04x) matches no added word\n", p4_added_rows[i].name,
                    (unsigned)p4_added_rows[i].mask, (unsigned)p4_added_rows[i].value);
            return 1;
        }
    for (i = class_first; i < P4_CLASS_ROWS; ++i)
        if (!class_hits[i]) {
            fprintf(stderr, "dead_row: class row %s matches no word\n", p4_class_rows[i].name);
            return 1;
        }
    printf("p4_class_rows=%u\n", P4_CLASS_ROWS - class_first);
    *added_out = added;
    *accepted4_out = accepted4;
    return 0;
}

/* The number of words the committed expected profile 4 set holds beyond the
 * expected profile 2 set. Derived from the generated header, so regenerating the
 * expected set updates this figure instead of leaving a hand-edited copy. */
static unsigned expected_added_count(void)
{
    unsigned word, added = 0;
    for (word = 0; word < JW_RATCHET_WORDS; ++word) {
        const unsigned byte = word >> 3, bit = 1u << (word & 7u);
        if ((jw_expected_accepted[3][byte] & bit) && !(jw_expected_accepted[1][byte] & bit))
            ++added;
    }
    return added;
}

/* Runs profile 4 in both modes and checks it against the table and the evidence
 * rows. control: 0 none, 1 flip an illegal word's class, 2 misclassify an
 * accepted legal word, 3 expect line-A to use vector 11, 4 drop an evidence row,
 * 5 drop a class row. */
static int run_profile4(jw_machine *m, jw_machine *snapshot, jw_machine *before, const uint8_t *accepted2,
                        int control, unsigned *accepted4_out)
{
    uint32_t word;
    unsigned mode, added = 0, accepted4 = 0, v;
    clock_t started = clock();
    memset(&p4, 0, sizeof(p4));
    if (control == 1) jw_classify_flip(0x4afc);
    if (control == 2) jw_classify_flip(0x4e71);   /* NOP, a legal word every profile runs */
    if (control == 3) p4_line_a_vector = 11;
    if (control) p4_modes = 1;
    if (control && control <= 3) p4_subset = 1;
    for (mode = 0; mode < p4_modes; ++mode)
        if (run_mode4(m, snapshot, before, mode)) return 1;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        p4.accepted[word] = (uint8_t)((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) &&
                                      p4.outcome[0][word] != OUT_UNSUPPORTED);
    }
    if (p4_check_classes()) return 1;
    if (p4_check_evidence(accepted2, control == 4, control == 5, &added, &accepted4)) return 1;
    {
        const unsigned expected_added = expected_added_count();
        unsigned accepted2_count = 0;
        for (word = 0; word < 65536u; ++word) accepted2_count += accepted2[word];
        printf("accepted4: profile4=%u profile2=%u added=%u\n", accepted4, accepted2_count, added);
        if (added != expected_added || accepted4 != accepted2_count + expected_added) {
            fprintf(stderr, "p4_added_count: profile 4 accepts %u words beyond profile 2, expected %u\n", added,
                    expected_added);
            return 1;
        }
    }
    for (mode = 0; mode < p4_modes; ++mode) {
        unsigned traps = 0, total = 0;
        for (v = 0; v < 64; ++v) { total += p4.vector_count[mode][v]; if (v >= 32 && v < 48) traps += p4.vector_count[mode][v]; }
        printf("outcomes: p4 %s retired=%u exceptions=%u (v4=%u v5=%u v6=%u v7=%u v8=%u v10=%u v11=%u v32-47=%u) other_fault=%u unsupported=%u dirty_words=%u\n",
               mode ? "user" : "supervisor", p4.retired[mode], total, p4.vector_count[mode][4], p4.vector_count[mode][5],
               p4.vector_count[mode][6], p4.vector_count[mode][7], p4.vector_count[mode][8], p4.vector_count[mode][10],
               p4.vector_count[mode][11], traps, p4.other_fault[mode], p4.unsupported[mode], p4.dirty[mode]);
    }
    printf("p4_elapsed_ms=%ld\n", (long)((clock()-started)*1000/CLOCKS_PER_SEC));
    *accepted4_out = accepted4;
    return 0;
}

/* ---- Generated statements --------------------------------------------- */

/* 8897 prints as 8,897. */
static const char *grouped(unsigned value)
{
    static char buffers[8][16];
    static unsigned next;
    char digits[16], *out = buffers[next++ % 8u];
    unsigned length = (unsigned)snprintf(digits, sizeof(digits), "%u", value), i, o = 0;
    for (i = 0; i < length; ++i) {
        if (i && (length - i) % 3u == 0) out[o++] = ',';
        out[o++] = digits[i];
    }
    out[o] = 0;
    return out;
}

/* ---- Accepted-set ratchet --------------------------------------------- */

/* The measured arrays hold one byte per word. The committed fixture packs the
 * same set one bit per word, so comparison and digest cover the exact
 * representation the header records. The destination is zeroed first so a
 * reused buffer never ORs stale bits from another profile. */
static void pack_bitmap(const uint8_t *accepted, uint8_t out[JW_RATCHET_BYTES])
{
    uint32_t word;
    memset(out, 0, JW_RATCHET_BYTES);
    for (word = 0; word < JW_RATCHET_WORDS; ++word)
        if (accepted[word]) out[word >> 3] |= (uint8_t)(1u << (word & 7u));
}

static uint64_t fnv1a64(const uint8_t *bytes, size_t length)
{
    uint64_t hash = JW_FNV1A64_OFFSET;
    size_t i;
    for (i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= JW_FNV1A64_PRIME;
    }
    return hash;
}

/* The generated expected-set header. Emitted by --statement ratchet and pasted
 * into tests/expected_accepted_sets.h; never typed from memory. */
static void print_ratchet(const uint8_t *a1, const uint8_t *a2, const uint8_t *a3, const uint8_t *a4)
{
    static uint8_t packed[4][JW_RATCHET_BYTES];
    const uint8_t *sets[4];
    uint64_t digest[4];
    unsigned profile, offset, i;

    sets[0] = a1; sets[1] = a2; sets[2] = a3; sets[3] = a4;
    for (profile = 0; profile < 4; ++profile) {
        pack_bitmap(sets[profile], packed[profile]);
        digest[profile] = fnv1a64(packed[profile], JW_RATCHET_BYTES);
    }
    printf("/* Generated by `jw-test-opcode-classes --statement ratchet` from the measured\n"
           " * accepted set of profiles 1, 2, 3 and 4. Do not hand-edit; regenerate with the\n"
           " * command above and review the diff. One bit per opcode word: bit (word & 7) of\n"
           " * byte (word >> 3). */\n");
    printf("#ifndef JW_TEST_EXPECTED_ACCEPTED_SETS_H\n#define JW_TEST_EXPECTED_ACCEPTED_SETS_H\n");
    printf("#include <stdint.h>\n\n");
    printf("#define JW_RATCHET_WORDS 65536u\n#define JW_RATCHET_BYTES 8192u\n\n");
    printf("static const uint8_t jw_expected_accepted[4][JW_RATCHET_BYTES] = {\n");
    for (profile = 0; profile < 4; ++profile) {
        printf("    {\n");
        for (offset = 0; offset < JW_RATCHET_BYTES; offset += 16u) {
            printf("        ");
            for (i = 0; i < 16u && offset + i < JW_RATCHET_BYTES; ++i)
                printf("0x%02x,", (unsigned)packed[profile][offset + i]);
            printf("\n");
        }
        printf("    },\n");
    }
    printf("};\n\n");
    printf("static const uint64_t jw_expected_digest[4] = {\n");
    for (profile = 0; profile < 4; ++profile)
        printf("    0x%016llxull,\n", (unsigned long long)digest[profile]);
    printf("};\n\n");
    printf("#endif\n");
}

/* Compare the packed measured set to the committed expected set. Marker:
 * ratchet_mismatch. Returns 0 when each committed expected bitmap matches its
 * digest and the measured XOR expected for a profile equals that profile's
 * declared delta; the differing words print in ascending order. An empty
 * declared delta with an empty difference is valid, not missing data. */
static int ratchet_check(const uint8_t measured[4][JW_RATCHET_BYTES],
                         const uint8_t expected[4][JW_RATCHET_BYTES],
                         const uint64_t *expected_digest,
                         const unsigned *declared_count,
                         const uint16_t (*declared_words)[JW_DECLARED_DELTA_MAX])
{
    static uint16_t words[JW_RATCHET_WORDS];
    unsigned profile, byte, bit;
    int failed = 0;
    for (profile = 0; profile < 4; ++profile) {
        unsigned added = 0, removed = 0, differences = 0, i;
        const uint64_t digest = fnv1a64(expected[profile], JW_RATCHET_BYTES);
        int delta_matches;
        for (byte = 0; byte < JW_RATCHET_BYTES; ++byte) {
            const uint8_t diff = (uint8_t)(measured[profile][byte] ^ expected[profile][byte]);
            for (bit = 0; bit < 8u; ++bit)
                if (diff & (1u << bit)) {
                    const uint32_t word = byte * 8u + bit;
                    words[differences++] = (uint16_t)word;
                    if (expected[profile][byte] & (1u << bit)) ++removed; else ++added;
                }
        }
        printf("ratchet: profile=%u added=%u removed=%u digest=0x%016llx expected=0x%016llx delta=%u\n",
               profile + 1, added, removed, (unsigned long long)digest,
               (unsigned long long)expected_digest[profile], declared_count[profile]);
        if (digest != expected_digest[profile]) {
            fprintf(stderr, "ratchet_mismatch: profile=%u digest=0x%016llx expected=0x%016llx\n",
                    profile + 1, (unsigned long long)digest,
                    (unsigned long long)expected_digest[profile]);
            failed = 1;
        }
        delta_matches = differences == declared_count[profile];
        for (i = 0; delta_matches && i < differences; ++i)
            if (words[i] != declared_words[profile][i]) delta_matches = 0;
        if (!delta_matches) {
            for (i = 0; i < differences; ++i) {
                const uint32_t word = words[i];
                fprintf(stderr, "ratchet_mismatch: profile=%u word=0x%04x expected=%u measured=%u\n",
                        profile + 1, (unsigned)word,
                        (unsigned)((expected[profile][word >> 3] >> (word & 7u)) & 1u),
                        (unsigned)((measured[profile][word >> 3] >> (word & 7u)) & 1u));
            }
            failed = 1;
        }
    }
    return failed;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* The block for docs/supported.md. Every figure comes from the tables and the
 * measured accepted set. */
/* The sorted names of the legal or privileged words a set does not accept. */
static unsigned unimplemented_names(const uint8_t *accepted, const char **names)
{
    unsigned name_count = 0, i;
    uint32_t word;
    for (word = 0; word < 65536u; ++word) {
        jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        const char *name;
        if ((c != JW_CLASS_LEGAL && c != JW_CLASS_PRIVILEGED) || accepted[word]) continue;
        name = jw_classify_mnemonic((uint16_t)word);
        for (i = 0; i < name_count; ++i) if (!strcmp(names[i], name)) break;
        if (i == name_count && name_count < 512u) names[name_count++] = name;
    }
    qsort(names, name_count, sizeof(names[0]), compare_names);
    return name_count;
}

static void print_summary(unsigned accepted1, unsigned accepted2, unsigned privileged, unsigned unimplemented,
                          const uint8_t *accepted, const uint8_t *accepted4)
{
    const char *names[512], *names4[512];
    unsigned name_count = unimplemented_names(accepted, names), name_count4 = unimplemented_names(accepted4, names4);
    unsigned i, flagged_rows = 0, corpus = 0, vector = 0, other = 0, count4 = 0, privileged4 = 0, unimplemented4 = 0;
    uint32_t word;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        count4 += accepted4[word];
        privileged4 += accepted4[word] && c == JW_CLASS_PRIVILEGED;
        unimplemented4 += (c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) && !accepted4[word];
    }
    for (i = 0; i < evidence_count; ++i)
        if (evidence_rows[i].kind != KIND_PAIR) {
            ++other;
            if (evidence_rows[i].flags & FORM_CORPUS) ++corpus;
            if (evidence_rows[i].flags & FORM_VECTOR) ++vector;
        }
    flagged_rows = other;
    /* grouped() rotates eight buffers: no more than eight calls per printf. */
    printf("The partial CPU decoder accepts %s of the %s opcode words on profiles 2 and 3 (%s legal and %s privileged), %s on profile 1",
           grouped(accepted2), grouped(65536u), grouped(accepted2 - privileged), grouped(privileged), grouped(accepted1));
    printf(" and %s on profile 4 (%s legal and %s privileged), which is %s more than profiles 2 and 3.\n",
           grouped(count4), grouped(count4 - privileged4), grouped(privileged4), grouped(count4 - accepted2));
    printf("The Programmer's Reference Manual defines %s further legal or privileged words for the plain MC68000 that profiles 2 and 3 do not accept; they are unimplemented and fault there, and profile 4 implements %s of them.\n",
           grouped(unimplemented), grouped(count4 - accepted2));
    printf("The other %s words are illegal (%s), line-A (%s) or line-F (%s) and fault too on profiles 1 to 3.\n",
           grouped(class_counts[JW_CLASS_ILLEGAL] + class_counts[JW_CLASS_LINE_A] + class_counts[JW_CLASS_LINE_F]),
           grouped(class_counts[JW_CLASS_ILLEGAL]), grouped(class_counts[JW_CLASS_LINE_A]),
           grouped(class_counts[JW_CLASS_LINE_F]));
    printf("On profiles 1 to 3 every word that is not accepted faults with `JW_FAULT_UNSUPPORTED_OPCODE` and changes nothing but the fault record.\n\n");
    printf("On profile 4 the %s illegal words raise vector 4, the %s line-A words vector 10 and the %s line-F words vector 11, and in user mode each of the %s privileged words raises vector 8.\n",
           grouped(class_counts[JW_CLASS_ILLEGAL]), grouped(class_counts[JW_CLASS_LINE_A]),
           grouped(class_counts[JW_CLASS_LINE_F]), grouped(class_counts[JW_CLASS_PRIVILEGED]));
    printf("The %s legal or privileged words it does not accept in supervisor mode, RESET among them, still fault with `JW_FAULT_UNSUPPORTED_OPCODE` and change nothing but the fault record.\n",
           grouped(unimplemented4));
    printf("The %s words it adds are covered by %s form rows of `tests/cpu_exceptions.h` besides %s rows for the exception classes, and each added word matches exactly one form row.\n\n",
           grouped(count4 - accepted2), grouped(P4_ADDED_ROWS), grouped(P4_CLASS_ROWS));
    printf("The accepted set is covered by %s form rows: %s pairs of `tests/cpu_pairs.h` and %s further rows, of which %s carry a pinned corpus case and %s a hand-derived vector.\n",
           grouped(evidence_count), grouped((unsigned)PAIRS), grouped(flagged_rows), grouped(corpus), grouped(vector));
    printf("Every accepted word matches a row, every row matches an accepted word, and the classification is the manual-derived table described under Opcode classification in the native contract.\n\n");
    printf("Not-implemented instructions, meaning manual instruction names with at least one legal or privileged word that is not accepted (an instruction listed here may still be partly implemented): ");
    for (i = 0; i < name_count; ++i) printf("%s%s", i ? ", " : "", names[i]);
    printf(".\n\n");
    printf("Not-implemented instructions on profile 4, by the same definition: ");
    for (i = 0; i < name_count4; ++i) printf("%s%s", i ? ", " : "", names4[i]);
    printf(".\n");
}

/* The block for docs/native-contract.md: one list line per leading name, with its
 * distinct operand forms in order of first appearance. */
static void print_forms(void)
{
    const char *leads[MAX_EVIDENCE + 64], *row_names[MAX_EVIDENCE + 64];
    char names[MAX_EVIDENCE + 64][48];
    unsigned lead_count = 0, i, j, k, row_count = 0;
    /* The forms of profiles 2 and 3 come first; the forms only profile 4 takes follow. */
    for (i = 0; i < evidence_count; ++i) row_names[row_count++] = evidence_rows[i].name;
    for (i = 0; i < P4_ADDED_ROWS; ++i) row_names[row_count++] = p4_added_rows[i].name;
    for (i = 0; i < row_count; ++i) {
        const char *name = row_names[i], *space = strchr(name, ' ');
        size_t length = space ? (size_t)(space - name) : strlen(name);
        char lead[48];
        if (length >= sizeof(lead)) length = sizeof(lead) - 1;
        memcpy(lead, name, length);
        lead[length] = 0;
        for (j = 0; j < lead_count; ++j) if (!strcmp(names[j], lead)) break;
        if (j == lead_count) {
            memcpy(names[lead_count], lead, length + 1);
            leads[lead_count] = names[lead_count];
            ++lead_count;
        }
    }
    for (j = 0; j < lead_count; ++j) {
        unsigned printed = 0;
        const char *seen[MAX_EVIDENCE + 64];
        printf("- `%s`", leads[j]);
        for (i = 0; i < row_count; ++i) {
            const char *name = row_names[i], *space = strchr(name, ' ');
            size_t length = space ? (size_t)(space - name) : strlen(name);
            if (strlen(leads[j]) != length || strncmp(name, leads[j], length) || !space) continue;
            for (k = 0; k < printed; ++k) if (!strcmp(seen[k], space + 1)) break;
            if (k < printed) continue;
            seen[printed++] = space + 1;
            printf("%s %s", printed == 1 ? ":" : ";", space + 1);
        }
        printf("\n");
    }
}

/* The set of words profile 4 accepts in supervisor mode, without the checks and
 * the report of run_profile4 (the generated statements print only the statement). */
static int p4_accepted_set(jw_machine *m, jw_machine *snapshot, jw_machine *before, uint8_t *accepted)
{
    uint32_t word;
    memset(&p4, 0, sizeof(p4));
    p4_modes = 1;
    if (run_mode4(m, snapshot, before, 0)) return 1;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        accepted[word] = (uint8_t)((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) &&
                                   p4.outcome[0][word] != OUT_UNSUPPORTED);
    }
    return 0;
}

/* ---- Agreement -------------------------------------------------------- */

static int run_agreement(int drop_evidence, int misclassify, int grow_profile1, int p4_control,
                         int ratchet_mutate, const char *statement)
{
    jw_machine *m = NULL, *snapshot = malloc(sizeof(*snapshot)), *before = malloc(sizeof(*before));
    static profile_result results[4];
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    uint32_t word, profile;
    unsigned i, accepted2 = 0, accepted1 = 0, unimplemented = 0, privileged_accepted = 0, dead = 0;
    unsigned refused_words = 0, covered_total = 0;
    static uint8_t covered[65536], row_hits[MAX_EVIDENCE];
    static unsigned row_refused[MAX_EVIDENCE];
    clock_t started = clock();
    int flipped = 0;
    if (!snapshot || !before || jw_machine_create(&config, &m) != JW_OK) { fprintf(stderr, "setup_failed\n"); return 1; }
    define_regions();
    /* A profile 4 control needs at most the profile 2 set to compare against; the
     * controls that fail on the class table need none. */
    for (profile = 1; profile <= 3; ++profile) {
        if (p4_control && (profile != 2 || p4_control <= 3)) continue;
        if (run_profile(m, snapshot, before, profile, &results[profile])) return 1;
    }
    if (p4_control) memcpy(&results[3], &results[2], sizeof(results[3]));
    for (word = 0; word < 65536u; ++word)
        if (results[2].accepted[word] != results[3].accepted[word]) {
            fprintf(stderr, "profile_mismatch: word=%04x profiles 2 and 3 disagree\n", (unsigned)word);
            return 1;
        }
    /* The profile 1 to 3 controls do not need the profile 4 run: it has its own. */
    if (!statement && (p4_control || !(drop_evidence || misclassify || grow_profile1))) {
        unsigned accepted4 = 0;
        const int status = run_profile4(m, snapshot, before, results[2].accepted, p4_control, &accepted4);
        if (status) return status;
        (void)accepted4;
        if (p4_control) return 0;     /* the control was not rejected */
        {
            static uint8_t packed[4][JW_RATCHET_BYTES];
            pack_bitmap(results[1].accepted, packed[0]);
            pack_bitmap(results[2].accepted, packed[1]);
            pack_bitmap(results[3].accepted, packed[2]);
            pack_bitmap(p4.accepted, packed[3]);
            if (ratchet_mutate) {
                /* A planted difference between measured and expected: the empty
                 * declared delta must reject it, and the same difference must
                 * pass once declared, so the allowance is proven reachable. */
                uint8_t expected[4][JW_RATCHET_BYTES];
                unsigned declared_zero[4] = {0u, 0u, 0u, 0u};
                unsigned declared_one[4] = {1u, 0u, 0u, 0u};
                uint16_t declared_word[4][JW_DECLARED_DELTA_MAX] = {{0}, {0}, {0}, {0}};
                memcpy(expected, jw_expected_accepted, sizeof(expected));
                packed[0][0] ^= 1u;       /* word 0x0000 of profile 1 now differs */
                if (!ratchet_check(packed, expected, jw_expected_digest, declared_zero, declared_word)) {
                    fprintf(stderr, "ratchet_mutate: the empty declared delta accepted a planted difference\n");
                    return 1;
                }
                if (ratchet_check(packed, expected, jw_expected_digest, declared_one, declared_word)) {
                    fprintf(stderr, "ratchet_mutate: a matching declared delta was rejected\n");
                    return 1;
                }
                return 1;                 /* the empty delta was rejected: the control passes */
            }
            /* The default path only: a control that skips a profile must never
             * compare a partial or stale bitmap. */
            if (!drop_evidence && !misclassify && !grow_profile1)
                if (ratchet_check(packed, jw_expected_accepted, jw_expected_digest,
                                  jw_declared_delta_count, jw_declared_delta_words)) return 1;
        }
    }
    if (misclassify) {
        for (word = 0; word < 65536u; ++word)
            if (results[2].accepted[word] && jw_classify_opcode((uint16_t)word) == JW_CLASS_LEGAL) {
                jw_classify_flip((uint16_t)word);
                flipped = 1;
                break;
            }
        if (!flipped) { fprintf(stderr, "control_setup: no accepted legal word\n"); return 2; }
    }
    /* Accepted words must be legal or privileged. */
    for (profile = 1; profile <= 3; ++profile)
        for (word = 0; word < 65536u; ++word) {
            jw_opcode_class c = jw_classify_opcode((uint16_t)word);
            if (results[profile].accepted[word] && c != JW_CLASS_LEGAL && c != JW_CLASS_PRIVILEGED) {
                fprintf(stderr, "accepted_not_legal: profile=%lu word=%04x class=%s\n", (unsigned long)profile,
                        (unsigned)word, jw_class_name(c));
                return 1;
            }
        }
    build_evidence(drop_evidence, grow_profile1);
    for (word = 0; word < 65536u; ++word) {
        for (i = 0; i < evidence_count; ++i)
            if (evidence_matches(&evidence_rows[i], word)) {
                covered[word] = 1;
                if (results[2].accepted[word]) row_hits[i] = 1;
                else ++row_refused[i];
            }
        accepted2 += results[2].accepted[word];
        accepted1 += results[1].accepted[word];
        if (results[2].accepted[word] && !covered[word]) {
            fprintf(stderr, "accepted_uncovered: word=%04x (%s) has no evidence row\n", (unsigned)word,
                    jw_classify_mnemonic((uint16_t)word));
            return 1;
        }
        {
            jw_opcode_class c = jw_classify_opcode((uint16_t)word);
            if ((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) && !results[2].accepted[word]) ++unimplemented;
            if (c == JW_CLASS_PRIVILEGED && results[2].accepted[word]) ++privileged_accepted;
            if (covered[word]) ++covered_total;
        }
    }
    for (i = 0; i < evidence_count; ++i) {
        const evidence *e = &evidence_rows[i];
        if (!row_hits[i]) {
            fprintf(stderr, "dead_row: %s (%04x/%04x) matches no accepted word\n", e->name,
                    (unsigned)e->mask, (unsigned)e->value);
            ++dead;
        }
        refused_words += row_refused[i];
        if (row_refused[i] && !statement) printf("row_refused: %s %04x/%04x words=%u\n", e->name, (unsigned)e->mask, (unsigned)e->value, row_refused[i]);
        if (e->kind == KIND_BREADTH && row_refused[i]) {
            fprintf(stderr, "breadth_row_refused: %s matches %u refused words\n", e->name, row_refused[i]);
            return 1;
        }
    }
    if (dead) return 1;
    /* Profile 1 accepts exactly the words of the legacy rows. */
    for (word = 0; word < 65536u; ++word) {
        int legacy = 0;
        for (i = 0; i < evidence_count; ++i)
            if (evidence_rows[i].kind == KIND_LEGACY && evidence_matches(&evidence_rows[i], word)) { legacy = 1; break; }
        if (legacy != results[1].accepted[word]) {
            if (legacy)
                fprintf(stderr, "profile1_set: word=%04x matches a legacy row but profile 1 refuses it\n", (unsigned)word);
            else
                fprintf(stderr, "profile1_set: word=%04x accepted by profile 1 without a legacy row\n", (unsigned)word);
            return 1;
        }
        if (results[1].accepted[word] && !results[2].accepted[word]) {
            fprintf(stderr, "profile1_set: word=%04x accepted by profile 1 but not by profile 2\n", (unsigned)word);
            return 1;
        }
    }
    (void)covered_total;
    if (statement) {
        if (!strcmp(statement, "summary")) {
            static uint8_t accepted4[65536];
            if (p4_accepted_set(m, snapshot, before, accepted4)) return 1;
            print_summary(accepted1, accepted2, privileged_accepted, unimplemented, results[2].accepted, accepted4);
        }
        else if (!strcmp(statement, "ratchet")) {
            static uint8_t accepted4[65536];
            if (p4_accepted_set(m, snapshot, before, accepted4)) return 1;
            print_ratchet(results[1].accepted, results[2].accepted, results[3].accepted, accepted4);
        }
        else print_forms();
        jw_machine_destroy(m);
        free(snapshot);
        free(before);
        return 0;
    }
    printf("classes: legal=%u privileged=%u illegal=%u line-A=%u line-F=%u spots=%u\n",
           class_counts[JW_CLASS_LEGAL], class_counts[JW_CLASS_PRIVILEGED], class_counts[JW_CLASS_ILLEGAL],
           class_counts[JW_CLASS_LINE_A], class_counts[JW_CLASS_LINE_F], SPOTS);
    printf("accepted: profile1=%u profile2=%u profile3=%u unimplemented=%u privileged_accepted=%u\n",
           accepted1, accepted2, accepted2, unimplemented, privileged_accepted);
    printf("evidence: rows=%u pending_rows=%u row_words_refused=%u dirty_words=%u full_compares=%u\n",
           evidence_count, pending_rows, refused_words, results[1].dirty + results[2].dirty + results[3].dirty,
           results[1].full_compares + results[2].full_compares + results[3].full_compares);
    printf("outcomes: p2 retired=%u other_fault=%u unsupported=%u\n", results[2].retired,
           results[2].other_fault, results[2].unsupported);
    printf("elapsed_ms=%ld\n", (long)((clock()-started)*1000/CLOCKS_PER_SEC));
    jw_machine_destroy(m);
    free(snapshot);
    free(before);
    return 0;
}

int main(int argc, char **argv)
{
    int flip = 0, drop = 0, mis = 0, grow = 0, p4_control = 0, ratchet_mutate = 0;
    const char *statement = NULL;
    if (argc > 3) { fprintf(stderr, "usage\n"); return 2; }
    if (argc >= 2) {
        if (!strcmp(argv[1], "--flip-class")) flip = 1;
        else if (!strcmp(argv[1], "--drop-evidence")) drop = 1;
        else if (!strcmp(argv[1], "--misclassify")) mis = 1;
        else if (!strcmp(argv[1], "--grow-profile1")) grow = 1;
        else if (!strcmp(argv[1], "--p4-flip-class")) p4_control = 1;
        else if (!strcmp(argv[1], "--p4-misclassify")) p4_control = 2;
        else if (!strcmp(argv[1], "--p4-wrong-vector")) p4_control = 3;
        else if (!strcmp(argv[1], "--p4-drop-evidence")) p4_control = 4;
        else if (!strcmp(argv[1], "--p4-drop-class-row")) p4_control = 5;
        else if (!strcmp(argv[1], "--ratchet-mutate")) ratchet_mutate = 1;
        else if (!strcmp(argv[1], "--statement") && argc == 3) statement = argv[2];
        else { fprintf(stderr, "usage\n"); return 2; }
    }
    if (statement && strcmp(statement, "summary") && strcmp(statement, "forms") && strcmp(statement, "ratchet")) {
        fprintf(stderr, "usage: --statement summary|forms|ratchet\n");
        return 2;
    }
    if (flip) jw_classify_flip(spots[0].word);
    if (class_mode()) return 1;
    (void)xrows; (void)xfails; (void)xrefusals; (void)xillegal; (void)xmove_sr_refused;
    return run_agreement(drop, mis, grow, p4_control, ratchet_mutate, statement);
}
