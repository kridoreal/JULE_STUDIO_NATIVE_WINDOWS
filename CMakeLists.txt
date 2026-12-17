cmake_minimum_required(VERSION 3.21)

project(JuleStudioNative VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.6 REQUIRED COMPONENTS Network Widgets Multimedia)

qt_standard_project_setup()

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

qt_add_executable(JuleStudioNative WIN32
    src/app_paths.cpp
    src/app_paths.h
    src/credential_store.cpp
    src/credential_store.h
    src/hosted_cloud_client.cpp
    src/hosted_cloud_client.h
    src/hosted_api_configuration.cpp
    src/hosted_api_configuration.h
    src/games/quiz/quiz_engine.cpp
    src/games/quiz/quiz_engine.h
    src/games/quiz/quiz_question_generator.cpp
    src/games/quiz/quiz_question_generator.h
    src/games/siapa/siapa_engine.cpp
    src/games/siapa/siapa_engine.h
    src/games/throwables/throwables_engine.cpp
    src/games/throwables/throwables_engine.h
    src/games/siapa/siapa_history_store.cpp
    src/games/siapa/siapa_history_store.h
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/games/labirin/maze_generator.cpp
    src/games/labirin/maze_generator.h
    src/games/labirin/labirin_game_engine.cpp
    src/games/labirin/labirin_game_engine.h
    src/games/labirin/labirin_history_store.cpp
    src/games/labirin/labirin_history_store.h
    src/games/labirin/player_manager.cpp
    src/games/labirin/player_manager.h
    src/games/mediashare/media_share_engine.cpp
    src/games/mediashare/media_share_engine.h
    src/games/voting/voting_engine.cpp
    src/games/voting/voting_engine.h
    src/server/local_compatibility_server.cpp
    src/server/local_compatibility_server.h
    src/settings_store.cpp
    src/settings_store.h
    src/windows_sapi_tts.cpp
    src/windows_sapi_tts.h
    src/live_bridge_manager.cpp
    src/live_bridge_manager.h
    src/speech_transcription_manager.cpp
    src/speech_transcription_manager.h
    src/speech_audio_converter.cpp
    src/speech_audio_converter.h
    src/games/tts/tts_engine.cpp
    src/games/tts/tts_engine.h
    src/games/warzone/warzone_engine.cpp
    src/games/warzone/warzone_engine.h
    src/games/interaction_war/interaction_war_engine.cpp
    src/games/interaction_war/interaction_war_engine.h
    src/games/story/story_engine.cpp
    src/games/story/story_engine.h
    src/games/singer/singer_engine.cpp
    src/games/singer/singer_engine.h
    src/games/singer/singer_audio_player.cpp
    src/games/singer/singer_audio_player.h
)

target_include_directories(JuleStudioNative PRIVATE src)
target_link_libraries(JuleStudioNative PRIVATE Qt6::Network Qt6::Widgets Qt6::Multimedia)
if(WIN32)
    target_link_libraries(JuleStudioNative PRIVATE Advapi32)
endif()
add_compile_definitions(JULE_APP_VERSION=\"${PROJECT_VERSION}\")

add_custom_command(TARGET JuleStudioNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/overlay"
        "$<TARGET_FILE_DIR:JuleStudioNative>/resources/overlay"
    VERBATIM
)
add_custom_command(TARGET JuleStudioNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/live-sidecar"
        "$<TARGET_FILE_DIR:JuleStudioNative>/live-sidecar"
    VERBATIM
)
add_custom_command(TARGET JuleStudioNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/speech-sidecar"
        "$<TARGET_FILE_DIR:JuleStudioNative>/speech-sidecar"
    VERBATIM
)
add_custom_command(TARGET JuleStudioNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/package.json"
        "$<TARGET_FILE_DIR:JuleStudioNative>/package.json"
    VERBATIM
)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/node_modules")
    add_custom_command(TARGET JuleStudioNative POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/node_modules"
            "$<TARGET_FILE_DIR:JuleStudioNative>/node_modules"
        VERBATIM
    )
endif()

install(TARGETS JuleStudioNative
    RUNTIME DESTINATION .
)
install(DIRECTORY resources/overlay
    DESTINATION resources
)
install(DIRECTORY live-sidecar speech-sidecar
    DESTINATION .
)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/node_modules")
    install(DIRECTORY node_modules
        DESTINATION .
    )
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.6 REQUIRED COMPONENTS Test)

    qt_add_executable(SettingsStoreTests
        src/settings_store.cpp
        src/settings_store.h
        tests/settings_store_test.cpp
    )
    target_include_directories(SettingsStoreTests PRIVATE src)
    target_link_libraries(SettingsStoreTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME SettingsStoreTests COMMAND SettingsStoreTests)

    qt_add_executable(CredentialStoreTests
        src/credential_store.cpp
        src/credential_store.h
        tests/credential_store_test.cpp
    )
    target_include_directories(CredentialStoreTests PRIVATE src)
    target_link_libraries(CredentialStoreTests PRIVATE Qt6::Core Qt6::Test)
    if(WIN32)
        target_link_libraries(CredentialStoreTests PRIVATE Advapi32)
    endif()
    add_test(NAME CredentialStoreTests COMMAND CredentialStoreTests)

    qt_add_executable(HostedApiConfigurationTests
        src/hosted_api_configuration.cpp
        src/hosted_api_configuration.h
        tests/hosted_api_configuration_test.cpp
    )
    target_include_directories(HostedApiConfigurationTests PRIVATE src)
    target_link_libraries(HostedApiConfigurationTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME HostedApiConfigurationTests COMMAND HostedApiConfigurationTests)

    qt_add_executable(HostedCloudClientTests
        src/credential_store.cpp
        src/credential_store.h
        src/hosted_api_configuration.cpp
        src/hosted_api_configuration.h
        src/hosted_cloud_client.cpp
        src/hosted_cloud_client.h
        tests/hosted_cloud_client_test.cpp
    )
    target_include_directories(HostedCloudClientTests PRIVATE src)
    target_link_libraries(HostedCloudClientTests PRIVATE
        Qt6::Core
        Qt6::Network
        Qt6::Test
    )
    if(WIN32)
        target_link_libraries(HostedCloudClientTests PRIVATE Advapi32)
    endif()
    add_test(NAME HostedCloudClientTests COMMAND HostedCloudClientTests)

    qt_add_executable(MazeGeneratorTests
        src/games/labirin/maze_generator.cpp
        src/games/labirin/maze_generator.h
        tests/maze_generator_test.cpp
    )
    target_include_directories(MazeGeneratorTests PRIVATE src)
    target_link_libraries(MazeGeneratorTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME MazeGeneratorTests COMMAND MazeGeneratorTests)

    qt_add_executable(LabirinPlayerTests
        src/games/labirin/maze_generator.cpp
        src/games/labirin/maze_generator.h
        src/games/labirin/player_manager.cpp
        src/games/labirin/player_manager.h
        tests/labirin_player_test.cpp
    )
    target_include_directories(LabirinPlayerTests PRIVATE src)
    target_link_libraries(LabirinPlayerTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME LabirinPlayerTests COMMAND LabirinPlayerTests)

    qt_add_executable(LabirinGameEngineTests
        src/games/labirin/labirin_game_engine.cpp
        src/games/labirin/labirin_game_engine.h
        src/games/labirin/maze_generator.cpp
        src/games/labirin/maze_generator.h
        src/games/labirin/player_manager.cpp
        src/games/labirin/player_manager.h
        tests/labirin_game_engine_test.cpp
    )
    target_include_directories(LabirinGameEngineTests PRIVATE src)
    target_link_libraries(LabirinGameEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME LabirinGameEngineTests COMMAND LabirinGameEngineTests)

    qt_add_executable(LabirinHistoryStoreTests
        src/games/labirin/labirin_history_store.cpp
        src/games/labirin/labirin_history_store.h
        tests/labirin_history_store_test.cpp
    )
    target_include_directories(LabirinHistoryStoreTests PRIVATE src)
    target_link_libraries(LabirinHistoryStoreTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME LabirinHistoryStoreTests COMMAND LabirinHistoryStoreTests)

    qt_add_executable(LocalCompatibilityServerTests
        src/credential_store.cpp
        src/credential_store.h
        src/hosted_cloud_client.cpp
        src/hosted_cloud_client.h
        src/hosted_api_configuration.cpp
        src/hosted_api_configuration.h
        src/games/quiz/quiz_engine.cpp
        src/games/quiz/quiz_engine.h
        src/games/siapa/siapa_engine.cpp
        src/games/siapa/siapa_engine.h
        src/games/throwables/throwables_engine.cpp
        src/games/throwables/throwables_engine.h
        src/games/siapa/siapa_history_store.cpp
        src/games/siapa/siapa_history_store.h
        src/games/labirin/labirin_game_engine.cpp
        src/games/labirin/labirin_game_engine.h
        src/games/labirin/labirin_history_store.cpp
        src/games/labirin/labirin_history_store.h
        src/games/labirin/maze_generator.cpp
        src/games/labirin/maze_generator.h
        src/games/labirin/player_manager.cpp
        src/games/labirin/player_manager.h
        src/games/mediashare/media_share_engine.cpp
        src/games/mediashare/media_share_engine.h
        src/games/voting/voting_engine.cpp
        src/games/voting/voting_engine.h
        src/server/local_compatibility_server.cpp
        src/server/local_compatibility_server.h
        src/settings_store.cpp
        src/settings_store.h
        src/windows_sapi_tts.cpp
        src/windows_sapi_tts.h
        src/live_bridge_manager.cpp
        src/live_bridge_manager.h
        src/speech_transcription_manager.cpp
        src/speech_transcription_manager.h
        src/speech_audio_converter.cpp
        src/speech_audio_converter.h
        src/games/tts/tts_engine.cpp
        src/games/tts/tts_engine.h
        src/games/warzone/warzone_engine.cpp
        src/games/warzone/warzone_engine.h
        src/games/interaction_war/interaction_war_engine.cpp
        src/games/interaction_war/interaction_war_engine.h
        src/games/story/story_engine.cpp
        src/games/story/story_engine.h
        src/games/singer/singer_engine.cpp
        src/games/singer/singer_engine.h
        src/games/singer/singer_audio_player.cpp
        src/games/singer/singer_audio_player.h
        tests/local_compatibility_server_test.cpp
    )
    target_include_directories(LocalCompatibilityServerTests PRIVATE src)
    target_link_libraries(LocalCompatibilityServerTests PRIVATE
        Qt6::Core
        Qt6::Network
        Qt6::Multimedia
        Qt6::Test
    )
    if(WIN32)
        target_link_libraries(LocalCompatibilityServerTests PRIVATE Advapi32)
    endif()
    add_test(NAME LocalCompatibilityServerTests COMMAND LocalCompatibilityServerTests)

    qt_add_executable(VotingEngineTests
        src/games/voting/voting_engine.cpp
        src/games/voting/voting_engine.h
        tests/voting_engine_test.cpp
    )
    target_include_directories(VotingEngineTests PRIVATE src)
    target_link_libraries(VotingEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME VotingEngineTests COMMAND VotingEngineTests)

    qt_add_executable(MediaShareEngineTests
        src/games/mediashare/media_share_engine.cpp
        src/games/mediashare/media_share_engine.h
        tests/media_share_engine_test.cpp
    )
    target_include_directories(MediaShareEngineTests PRIVATE src)
    target_link_libraries(MediaShareEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME MediaShareEngineTests COMMAND MediaShareEngineTests)

    qt_add_executable(ThrowablesEngineTests
        src/games/throwables/throwables_engine.cpp
        src/games/throwables/throwables_engine.h
        tests/throwables_engine_test.cpp
    )
    target_include_directories(ThrowablesEngineTests PRIVATE src)
    target_link_libraries(ThrowablesEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME ThrowablesEngineTests COMMAND ThrowablesEngineTests)

    qt_add_executable(QuizEngineTests
        src/games/quiz/quiz_engine.cpp
        src/games/quiz/quiz_engine.h
        tests/quiz_engine_test.cpp
    )
    target_include_directories(QuizEngineTests PRIVATE src)
    target_link_libraries(QuizEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME QuizEngineTests COMMAND QuizEngineTests)

    qt_add_executable(QuizQuestionGeneratorTests
        src/games/quiz/quiz_question_generator.cpp
        src/games/quiz/quiz_question_generator.h
        tests/quiz_question_generator_test.cpp
    )
    target_include_directories(QuizQuestionGeneratorTests PRIVATE src)
    target_link_libraries(QuizQuestionGeneratorTests PRIVATE
        Qt6::Core
        Qt6::Network
        Qt6::Test
    )
    add_test(NAME QuizQuestionGeneratorTests COMMAND QuizQuestionGeneratorTests)

    qt_add_executable(SiapaEngineTests
        src/games/siapa/siapa_engine.cpp
        src/games/siapa/siapa_engine.h
        src/games/siapa/siapa_history_store.cpp
        src/games/siapa/siapa_history_store.h
        tests/siapa_engine_test.cpp
    )
    target_include_directories(SiapaEngineTests PRIVATE src)
    target_link_libraries(SiapaEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME SiapaEngineTests COMMAND SiapaEngineTests)

    qt_add_executable(SiapaHistoryStoreTests
        src/games/siapa/siapa_history_store.cpp
        src/games/siapa/siapa_history_store.h
        tests/siapa_history_store_test.cpp
    )
    target_include_directories(SiapaHistoryStoreTests PRIVATE src)
    target_link_libraries(SiapaHistoryStoreTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME SiapaHistoryStoreTests COMMAND SiapaHistoryStoreTests)

    qt_add_executable(WarzoneEngineTests
        src/games/warzone/warzone_engine.cpp
        src/games/warzone/warzone_engine.h
        tests/warzone_engine_test.cpp
    )
    target_include_directories(WarzoneEngineTests PRIVATE src)
    target_link_libraries(WarzoneEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME WarzoneEngineTests COMMAND WarzoneEngineTests)

    qt_add_executable(TtsEngineTests
        src/games/tts/tts_engine.cpp
        src/games/tts/tts_engine.h
        tests/tts_engine_test.cpp
    )
    target_include_directories(TtsEngineTests PRIVATE src)
    target_link_libraries(TtsEngineTests PRIVATE
        Qt6::Core
        Qt6::Network
        Qt6::Test
    )
    add_test(NAME TtsEngineTests COMMAND TtsEngineTests)

    qt_add_executable(InteractionWarEngineTests
        src/games/interaction_war/interaction_war_engine.cpp
        src/games/interaction_war/interaction_war_engine.h
        tests/interaction_war_engine_test.cpp
    )
    target_include_directories(InteractionWarEngineTests PRIVATE src)
    target_link_libraries(InteractionWarEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME InteractionWarEngineTests COMMAND InteractionWarEngineTests)

    qt_add_executable(StoryEngineTests
        src/games/story/story_engine.cpp
        src/games/story/story_engine.h
        tests/story_engine_test.cpp
    )
    target_include_directories(StoryEngineTests PRIVATE src)
    target_link_libraries(StoryEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME StoryEngineTests COMMAND StoryEngineTests)

    qt_add_executable(SingerEngineTests
        src/games/singer/singer_engine.cpp
        src/games/singer/singer_engine.h
        tests/singer_engine_test.cpp
    )
    target_include_directories(SingerEngineTests PRIVATE src)
    target_link_libraries(SingerEngineTests PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME SingerEngineTests COMMAND SingerEngineTests)

    qt_add_executable(SpeechAudioConverterTests
        src/speech_audio_converter.cpp
        src/speech_audio_converter.h
        tests/speech_audio_converter_test.cpp
    )
    target_include_directories(SpeechAudioConverterTests PRIVATE src)
    target_link_libraries(SpeechAudioConverterTests PRIVATE
        Qt6::Core
        Qt6::Multimedia
        Qt6::Test
    )
    add_test(NAME SpeechAudioConverterTests COMMAND SpeechAudioConverterTests)
endif()
