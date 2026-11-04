# Write a C++ file that holds the bytes of the function table JSON (INPUT) as an array (OUTPUT).
file(READ "${INPUT}" content HEX)
string(LENGTH "${content}" length)
math(EXPR size "${length} / 2")
set(bytes "")
set(position 0)
while (position LESS length)
  string(SUBSTRING "${content}" ${position} 64 chunk)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," chunk "${chunk}")
  string(APPEND bytes "${chunk}\n")
  math(EXPR position "${position} + 64")
endwhile ()
file(
  WRITE "${OUTPUT}"
  "// Made by EmbedFunctionTable.cmake from maparser_functions.json. Do not change.\n"
  "#include <array>\n#include <string_view>\n\n"
  "#include \"moa/maparser/Functions.h\"\n\n"
  "namespace moa::maparser\n{\n\nnamespace\n{\n"
  "constexpr std::array<unsigned char, ${size}> k_Bytes {\n${bytes}};\n} // namespace\n\n"
  "std::string_view BuiltInFunctionTable()\n{\n"
  "\treturn {reinterpret_cast<const char*>(k_Bytes.data()), k_Bytes.size()};\n}\n\n"
  "} // namespace moa::maparser\n"
)
