# RTE (Runtime Texture Enhancement, RTE by Press5elect, GPL-3.0-or-later; third_party/rte, unmodified):
# larger versions of the game's textures (core/rend/vulkan/texture_enhancer.cpp). The PS5 title always has
# it; -DUSE_RTE=ON gives it to a PC build, which is how it is tested.
set(RTE_DIR ${CMAKE_SOURCE_DIR}/shell/ps5/third_party/rte)
set(RTE_SOURCES
	${RTE_DIR}/src/cache.cpp ${RTE_DIR}/src/classifier.cpp ${RTE_DIR}/src/config.cpp
	${RTE_DIR}/src/reference.cpp ${RTE_DIR}/src/reference_bc.cpp ${RTE_DIR}/src/reference_fsr.cpp
	${RTE_DIR}/src/reference_fsrcnn.cpp ${RTE_DIR}/src/reference_esr.cpp
	${RTE_DIR}/src/scaler.cpp ${RTE_DIR}/src/scheduler.cpp ${RTE_DIR}/src/shaders.cpp ${RTE_DIR}/src/vk_backend.cpp)
add_library(rte STATIC ${RTE_SOURCES})
set_target_properties(rte PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
target_include_directories(rte PUBLIC ${RTE_DIR}/include PRIVATE ${RTE_DIR}/src ${CMAKE_SOURCE_DIR}/core/deps/Vulkan-Headers/include)
target_compile_definitions(rte PRIVATE VK_NO_PROTOTYPES)
target_compile_options(rte PRIVATE -w)
# They round as written, as RTE builds them.
set_source_files_properties(${RTE_DIR}/src/reference.cpp ${RTE_DIR}/src/reference_fsr.cpp
	${RTE_DIR}/src/reference_fsrcnn.cpp ${RTE_DIR}/src/reference_esr.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
target_compile_definitions(${PROJECT_NAME} PRIVATE USE_RTE)
target_link_libraries(${PROJECT_NAME} PRIVATE rte)
