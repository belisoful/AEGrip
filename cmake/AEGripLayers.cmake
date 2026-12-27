# The layers of Docs/Layering.md that the include check enforces, read by AEGripCheckLayers.cmake.
# A name is a file's path under include/aegrip/ or src/, without its extension. The folders gpu/,
# mac/, and win/ hold tools unless a name is listed as a store. The folders of ae/ and adapters/, and raw/, are layers of their own.

# From the lowest to the highest. ae/effect and ae/ui are one layer. raw/ belongs to the bridge.
set(AEGRIP_LAYER_ORDER tools stores ae/host ae/effect ae/ext ae/features ae/archetypes ae/bridge adapters)

set(AEGRIP_LAYER_TOOLS
  core/Codec
  core/ColorGamut
  core/Curve
  core/CustomInterpolation
  core/Digest
  core/Divider
  core/Error
  core/FlatType
  core/FolderWatcher
  core/FontCatalog
  core/Gradient
  core/Histogram
  core/Image
  core/JsonValue
  core/KernelCatalog
  core/KernelGeometry
  core/KernelLayout
  core/KernelMetadata
  core/KernelTile
  core/KernelValues
  core/LicensingProviders
  core/LicensingSeam
  core/Overlay
  core/OverlayPath
  core/OverlayPoint
  core/ParameterType
  core/Path
  core/Plist
  core/Rules
  core/Services
  core/SharedCache
  core/SharedFile
  core/StringTable
  core/Timecode
  core/Transform2D
  core/Types
  core/Uuid
  core/Value
  core/ValueDictionary
  core/Watermark)

set(AEGRIP_LAYER_STORES
  core/FxFactoryLicensing
  core/StoreKitLicensing
  core/StoreKitTransaction
  core/StoreProviders
  mac/FxFactoryRuntime
  mac/StoreKitLauncher
  mac/StoreKitSignature)
