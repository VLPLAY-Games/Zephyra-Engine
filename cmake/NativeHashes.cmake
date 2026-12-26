file(SHA256 "${PLAYER}" player_hash)
file(SHA256 "${ASSETS}" assets_hash)
file(WRITE "${OUTPUT}.tmp" "#pragma once\n#define PLAYER_SHA256 \"${player_hash}\"\n#define ASSETS_SHA256 \"${assets_hash}\"\n")
configure_file("${OUTPUT}.tmp" "${OUTPUT}" COPYONLY)
