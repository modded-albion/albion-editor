add_library(
  unityfs STATIC
  include/moa/unityfs/AssetSet.h
  include/moa/unityfs/Bundle.h
  include/moa/unityfs/BundleWriter.h
  include/moa/unityfs/ByteSource.h
  include/moa/unityfs/NodeContent.h
  include/moa/unityfs/Objects.h
  include/moa/unityfs/SerializedFile.h
  include/moa/unityfs/SerializedFileWriter.h
  src/AssetSet.cpp
  src/Bundle.cpp
  src/BundleWriter.cpp
  src/ByteSource.cpp
  src/MappedFileSource.cpp
  src/Objects.cpp
  src/SerializedFile.cpp
  src/SerializedFileWriter.cpp
)
target_include_directories(unityfs PUBLIC include)
target_link_libraries(unityfs PUBLIC moa_common PRIVATE lz4::lz4)
if (EMSCRIPTEN)
  target_sources(unityfs PRIVATE include/moa/unityfs/WebFileSource.h src/WebFileSource.cpp)
else ()
  # The browser build reads bundles only. The writer of large bundles uses threads and files.
  target_sources(
    unityfs PRIVATE include/moa/unityfs/BundleStreamWriter.h src/BundleStreamWriter.cpp
                    include/moa/unityfs/TextAssetPatch.h src/TextAssetPatch.cpp
  )
endif ()
moa_set_warnings(unityfs)
