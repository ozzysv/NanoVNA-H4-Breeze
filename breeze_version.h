#ifndef BREEZE_VERSION_H
#define BREEZE_VERSION_H

// Each development patch updates BREEZE_PATCH. For a release, omit it.
// Keep the upstream NanoVNA-H VERSION independent of this label.
#define BREEZE_BASE_VERSION "1.2.50"
#define BREEZE_VERSION "0.9.0"
#define BREEZE_PATCH   "0079"

#ifdef BREEZE_PATCH
#define BREEZE_VERSION_LABEL BREEZE_VERSION "-" BREEZE_PATCH
#else
#define BREEZE_VERSION_LABEL BREEZE_VERSION
#endif

#endif
