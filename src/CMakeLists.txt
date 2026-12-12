add_library(asteroid-assistant main.cpp Assistant.cpp QrCodeItem.cpp)
set_target_properties(asteroid-assistant PROPERTIES PREFIX "")

asteroid_app_qml_module(asteroid-assistant
	main.qml
	MainPage.qml
	HistoryPage.qml
	ConversationPage.qml
	SettingsPage.qml
	PhoneSetupPage.qml
	KeyEntryPage.qml
	ChatGptPage.qml
	EditPage.qml
	ChoicePage.qml
	PlanWelcome.qml
	ScrollPage.qml
	SettingRow.qml
	RoundButton.qml
	MicButton.qml
	Arc.qml
	BusyArc.qml
)

target_link_libraries(asteroid-assistant
	PRIVATE
		assistantcore
		assistantaudio
		Asteroid::AsteroidApp6
		Qt6::Quick
)
if(QRENCODE_FOUND)
	target_compile_definitions(asteroid-assistant PRIVATE HAVE_QRENCODE)
	target_link_libraries(asteroid-assistant PRIVATE PkgConfig::QRENCODE)
endif()

install(TARGETS asteroid-assistant DESTINATION ${CMAKE_INSTALL_LIBDIR})
