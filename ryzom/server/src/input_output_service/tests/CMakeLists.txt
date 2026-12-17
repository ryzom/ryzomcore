# Chat translation: the provider in server_share (HTTP envelope, JSON answer parser, factory).
# The translator queue/cache/breaker tests join this target with the translator step.

add_test_executable(ryzom_chat_translation_test
        chat_translation.test.cpp
        ../chat_translator.cpp
)
target_link_libraries(ryzom_chat_translation_test
        PRIVATE
        Ryzom::servershare
        NeL::misc
        NeL::web
)
target_include_directories(ryzom_chat_translation_test
        PRIVATE
        ${RZ_SERVER_SRC_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/..
)
