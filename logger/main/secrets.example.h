#pragma once
// Copy to secrets.h and set your own password (8 to 63 characters).
#define AP_PASSWORD ""

_Static_assert(sizeof AP_PASSWORD > 8, "set the Wi-Fi password in secrets.h");
