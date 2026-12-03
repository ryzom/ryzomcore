FILE(GLOB SRCS *.cpp)
FILE(GLOB HDRS *.h)

SOURCE_GROUP("" FILES ${SRCS} ${HDRS})

# The purpose-built editing widgets and dialogs of the NeL Material Editor. They know nothing of the application
# shell: documents, undo and settings reach them through signals and small interfaces.
ADD_LIBRARY(nl_material_editor_widgets STATIC ${SRCS} ${HDRS})

# consumers include the headers as "widgets/<name>.h"
TARGET_INCLUDE_DIRECTORIES(nl_material_editor_widgets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)

TARGET_LINK_LIBRARIES(nl_material_editor_widgets
		PUBLIC
		NeL::misc
		Qt::Core
		Qt::Gui
		Qt::Widgets
)

NL_DEFAULT_PROPS(nl_material_editor_widgets "NeL, Tools, 3D: Material Editor Widgets")
NL_ADD_RUNTIME_FLAGS(nl_material_editor_widgets)

IF(WITH_NEL_TESTS)
  ADD_SUBDIRECTORY(tests)
ENDIF()
