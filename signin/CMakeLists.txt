find_package(Qt6 REQUIRED COMPONENTS Quick WebEngineQuick)

qt_add_executable(asteroid-assistant-signin main.cpp SignInController.cpp)
qt_add_qml_module(asteroid-assistant-signin
	URI Signin
	VERSION 1.0
	RESOURCE_PREFIX "/"
	NO_PLUGIN
	QML_FILES SignIn.qml
)
target_link_libraries(asteroid-assistant-signin PRIVATE assistantcore Qt6::Quick Qt6::WebEngineQuick)
install(TARGETS asteroid-assistant-signin DESTINATION ${CMAKE_INSTALL_BINDIR})
