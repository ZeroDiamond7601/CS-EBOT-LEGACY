static uint32_t g_seed = static_cast<uint32_t>(time(nullptr));
int frand(void)
{
	g_seed = 214013u * g_seed + 2531011u;
	return (g_seed >> 16) & 0x7FFF;
}

// https://vigna.di.unimi.it/xorshift/xoroshiro128plus.c
static uint64_t randomState[2] = {0x123456789ABCDEF0ULL, 0xABCDEF0123456789ULL};
uint64_t fnext(void)
{
	const uint64_t s0 = randomState[0];
	uint64_t s1 = randomState[1];
	const uint64_t result = s0 + s1;
	s1 ^= s0;
	randomState[0] = ((s0 << 55) | (s0 >> 9)) ^ s1 ^ (s1 << 14);
	randomState[1] = (s1 << 36) | (s1 >> 28);
	return result;
}
