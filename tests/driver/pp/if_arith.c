/* #if arithmetic in intmax_t and uintmax_t (C11 6.10.1p4). */
#if -1 > 0u
ok1
#else
bad1
#endif
#if -1 < 0 && !(0u - 1 < 0)
ok2
#endif
#if 18446744073709551615u == -1
ok3
#endif
#if 0xffffffffffffffff > 0
ok4
#endif
#if -9223372036854775807 - 1 < 0
ok5
#endif
#if 2 || 1 / 0
ok6
#endif
#if (0 ? 1u : -1) > 0
ok7
#endif
#if '\377' < 0
ok8
#endif
#if u'\xffff' > 0 && U'\xffffffff' > 0
ok9
#endif
#if (-1 >> 63) == -1 && (-1u >> 63) == 1
ok10
#endif
#if UNDEFINED_NAME == 0 && !defined UNDEFINED_NAME && !defined(UNDEFINED_NAME)
ok11
#endif
#if ~0u == 18446744073709551615u && ~0 == -1
ok12
#endif
#if (-1) / 2u > 0 && -7 / 2 == -3 && -7 % 2 == -1
ok13
#endif
#if 0 && (1 / 0)
bad14
#else
ok14
#endif
#define ZERO 0
#define ONE 1
#if ZERO
bad15
#elif ONE + ZERO
ok15
#elif 1 / 0
bad15
#else
bad15
#endif
#if 1 ? 2 : (1 / 0)
ok16
#endif
#if 0x10 == 16 && 010 == 8 && 10UL == 10 && 10llu == 10 && 10Ull == 10
ok17
#endif
#if 'ab' == 24930 && L'\377' == 255 && '\0' == 0 && '\n' == 10
ok18
#endif
#define DEF defined(ONE)
#if DEF && defined ONE
ok19
#endif
#if (1 << 3) == 8 && (16 >> 2) == 4 && (5 & 3) == 1 && (5 | 3) == 7 && (5 ^ 3) == 6
ok20
#endif
#if 0
#if 1 / 0
#else garbage that is never looked at
#endif
#elif 0
bad21
#else
ok21
#endif
