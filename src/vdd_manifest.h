/*
 * The one virtual display driver release DeckDisplay installs, pinned by checksum.
 *
 * Source:  https://github.com/VirtualDrivers/Virtual-Display-Driver  (signed by SignPath Foundation)
 * To move to a newer release: change the version, URL path, size and SHA-256 together, and re-run the tests.
 */
#ifndef DD_VDD_MANIFEST_H
#define DD_VDD_MANIFEST_H

#define VDD_VERSION   "26.12.3"
#define VDD_ZIP_NAME  L"VirtualDisplayDriver-x64.Driver.Only.zip"
#define VDD_HOST      L"github.com"
#define VDD_URL_PATH  L"/VirtualDrivers/Virtual-Display-Driver/releases/download/26.12.3/VirtualDisplayDriver-x64.Driver.Only.zip"
#define VDD_SIZE      189381UL
#define VDD_SHA256    "9238068c6288e05445381e7bfb111d71e1a554d44f5f9293d5156d181c83c066"
#define VDD_HWID      L"Root\\MttVDD"
#define VDD_DATA_DIR  L"C:\\VirtualDisplayDriver"   /* where the driver reads vdd_settings.xml and user_edid.bin */

#endif
