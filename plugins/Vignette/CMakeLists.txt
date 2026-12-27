aegrip_add_plugin(NAME Vignette
  BUNDLE_ID org.belisoful.aegrip.vignette
  VERSION 0.1.0
  COPYRIGHT "Copyright © 2026 Belisoful"
  SOURCES VignetteEffect.cpp
  KERNELS VignetteKernel.slang
  KERNEL_ENTRY vignette
  LIBRARIES AEGrip::ofxgrip)
