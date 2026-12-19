# cmake -DBANK_DIR=... -DSOUND_SRC=... -DDST=<bundle>/Contents/Resources/Bank -P copy_bank.cmake
# Copies sensei_bank.txt and every sound file listed in files.txt (paths relative to SOUND_SRC) into DST/sounds/..., skipping files that are already there unchanged.
file(READ "${BANK_DIR}/files.txt" LIST)
string(REGEX REPLACE "\n$" "" LIST "${LIST}")
string(REPLACE "\n" ";" FILES "${LIST}")
file(MAKE_DIRECTORY "${DST}/sounds")
file(COPY "${BANK_DIR}/sensei_bank.txt" DESTINATION "${DST}")
foreach(f IN LISTS FILES)
    get_filename_component(d "${f}" DIRECTORY)
    file(COPY "${SOUND_SRC}/${f}" DESTINATION "${DST}/sounds/${d}")
endforeach()
