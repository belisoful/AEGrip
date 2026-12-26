# The layers of Docs/Layering.md that the include check enforces, read by AEGripCheckLayers.cmake.
# A name is a file's path under include/aegrip/ or src/, without its extension. The folders gpu/,
# mac/, and win/ hold tools. The folders of ae/ and adapters/, and raw/, are layers of their own.

# From the lowest to the highest. ae/effect and ae/ui are one layer. raw/ belongs to the bridge.
set(AEGRIP_LAYER_ORDER tools stores ae/host ae/effect ae/ext ae/features ae/archetypes ae/bridge adapters)

set(AEGRIP_LAYER_TOOLS
  core/Codec
  core/ColorGamut
  core/Digest
  core/Error
  core/FlatType
  core/Image
  core/JsonValue
  core/Services
  core/SharedCache
  core/StringTable
  core/Timecode
  core/Transform2D
  core/Types
  core/Uuid
  core/Value)

set(AEGRIP_LAYER_STORES)
