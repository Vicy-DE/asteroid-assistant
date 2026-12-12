find_package(Qt6 REQUIRED COMPONENTS Test)

foreach(test tst_sseparser tst_anthropic tst_openai tst_chatgptauth tst_config tst_store tst_audio tst_setupserver tst_stt)
	add_executable(${test} ${test}.cpp MockHttpServer.h TestUtil.h)
	target_link_libraries(${test} PRIVATE assistantcore Qt6::Test OpenSSL::Crypto)
	target_compile_definitions(${test} PRIVATE TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
	add_test(NAME ${test} COMMAND ${test})
endforeach()
