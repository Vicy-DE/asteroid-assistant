add_library(assistantcore STATIC
	Paths.cpp
	SecureFile.cpp
	Config.cpp
	SseParser.cpp
	ChatTypes.cpp
	ChatProvider.cpp
	AnthropicProvider.cpp
	OpenAiProvider.cpp
	ChatGptAuth.cpp
	SttClient.cpp
	AudioUtil.cpp
	TextCleanup.cpp
	Store.cpp
	SetupServer.cpp
)
set_target_properties(assistantcore PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC ON)
target_include_directories(assistantcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(assistantcore PUBLIC Qt6::Core Qt6::Network Qt6::Sql OpenSSL::Crypto)
