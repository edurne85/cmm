Z_S    = $00   data-stack pointer (little endian, grows down)
Z_FP   = $02   frame pointer
Z_RV   = $08   return value area (8 bytes)
Z_VB   = $10   expression value buffers, 8 bytes each (count = f->maxdepth)
Z_PTR  = $50   runtime pointer slots used for (ptr),Y addressing
Z_HELP = $58   scratch used by the runtime helpers
