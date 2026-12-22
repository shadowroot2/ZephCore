#pragma once
// Host-only devicetree boundary: no node, alias or property exists, so code
// gated on one compiles out.
#define DT_PATH(...) 0
#define DT_ALIAS(alias) 0
#ifndef DT_NODELABEL
#define DT_NODELABEL(label) #label
#endif
#define DT_NODE_EXISTS(node) 0
#define DT_NODE_HAS_PROP(node, prop) 0
#define DT_HAS_COMPAT_STATUS_OKAY(compat) 0
