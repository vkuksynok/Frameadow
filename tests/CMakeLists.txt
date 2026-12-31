find_package(Qt6 REQUIRED COMPONENTS Network Test)

function(add_photo_test name)
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE photos photosplugin Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_FORCE_STDERR_LOGGING=set:1")
endfunction()

add_photo_test(tst_core)
target_compile_definitions(tst_core PRIVATE I18N_FOLDER="${PROJECT_SOURCE_DIR}/i18n"
    PACKAGE_FOLDER="${PROJECT_SOURCE_DIR}/store/package")

# The window tests take a while, so they run as independent parts.
qt_add_executable(tst_ui tst_ui.cpp)
target_link_libraries(tst_ui PRIVATE photos photosplugin Qt6::Network Qt6::Test Qt6::GuiPrivate)
set(library_tests collectionIsIndexed tileSizesAndScrolling searchFilters openAndBrowse zoomAndPan rotationIsSaved
    favoritesAndAlbums selection folders infoPaneAndRename nameFieldBelongsToItsPhoto photosOutsideTheSources
    gridKeepsItsPlace changesFromOtherPrograms deletingWithoutRecycleBin settingsPage smallWindow
    deleteMovesToTheNextPhoto)
set(viewer_tests menusAndDialogs slideshow slideshowWithTwoPhotos unsavedEditsAreKept severalPages nativeDialogs cropAndSaveCopy
    filtersAndAdjustments drawing specialFiles lightTheme fullScreenAndMaximize textIsNeverMarkup turnedOnTheScreenOnly
    doubleClickWhileZooming)
# storeScreenshots is left out: it makes pictures for the Microsoft Store and tests nothing.
set(video_tests videoPlays videoControls videoKeys videoFilesCanBeChanged videoWithoutLength videoStandingStill brokenVideo
    videosAmongPhotos slideshowWithVideos videoIsTurned)
set(language_tests languages:de languages:es languages:fr languages:ja languages:pt languages:uk)
# Without a console QtTest reports to the debugger only, unless it is told to use stderr.
function(add_ui_test name)
    add_test(NAME ${name} COMMAND tst_ui ${ARGN} noWarnings)
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>;QT_FORCE_STDERR_LOGGING=set:1")
endfunction()
foreach(test ${language_tests})
    string(REPLACE ":" "_" name ${test})
    add_ui_test(tst_ui_${name} ${test})
endforeach()
foreach(part library viewer video)
    list(LENGTH ${part}_tests count)
    math(EXPR middle "(${count} + 1) / 2")
    list(SUBLIST ${part}_tests 0 ${middle} first)
    list(SUBLIST ${part}_tests ${middle} -1 second)
    foreach(half first second)
        add_ui_test(tst_ui_${part}_${half} ${${half}})
    endforeach()
endforeach()
