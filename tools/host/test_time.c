#include <assert.h>
#include <stdio.h>

#include "tesla.h"
#include "timeutil.h"
#include "version.h"

int main(void)
{
    assert(age_ms(1000, 400) == 600);
    assert(age_ms(1000, 1001) == 0);          // frame arrived after the clock was read
    assert(age_ms(5, 0xFFFFFFF0u) == 21);     // counter wrap
    const unsigned char d[8] = { 0, 0x90 };
    float v;
    tesla_frame(0x292, d, 8, 2001);
    assert(tesla_get(T_SOC, 2000, &v));       // newer than "now" is not stale
    assert(tesla_get(T_SOC, 7001, &v));
    assert(!tesla_get(T_SOC, 7002, &v));
    assert(version_newer("0.13.1", "0.13.0"));
    assert(version_newer("0.100.0", "0.99.9"));
    assert(!version_newer("0.13.0", "0.13.0"));
    assert(!version_newer("0.12.9", "0.13.0"));
    assert(!version_newer("junk", "0.13.0"));
    puts("time and version check ok");
    return 0;
}
