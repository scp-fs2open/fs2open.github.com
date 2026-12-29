
set(source_files)

add_file_folder(""
    main.cpp
    test_stubs.cpp
)

add_file_folder("Actions"
)

add_file_folder("Actions\\\\Expression"
	actions/expression/test_ExpressionParser.cpp
)

add_file_folder("Autopilot"
    autopilot/test_nav_deselect.cpp
)

add_file_folder("Bmpman"
    bmpman/test_bmpman_evict.cpp
    bmpman/test_eff.cpp
)

add_file_folder("CFile"
    cfile/cfile.cpp
)

add_file_folder("Texture Cache"
    texcache/test_tex_cache.cpp
)

add_file_folder("DDS Utils"
    ddsutils/test_ddsutils.cpp
)

add_file_folder("ControlConfig"
    controlconfig/test_abs_axis.cpp
    controlconfig/test_bindings.cpp
)

if (FSO_BUILD_WITH_FFMPEG)
    add_file_folder("Cutscene"
        cutscene/test_subtitle_decoder.cpp
    )
endif()

add_file_folder("Globalincs"
    globalincs/test_flagset.cpp
    globalincs/test_polymorphic.cpp
    globalincs/test_safe_strings.cpp
    globalincs/test_utility.cpp
    globalincs/test_version.cpp
)

add_file_folder("Graphics"
	   graphics/test_font.cpp
	   graphics/test_generic_anim_stream.cpp
	   graphics/test_material.cpp
	   graphics/test_matrix.cpp
	   graphics/test_post_processing.cpp
	   graphics/test_shader_types.cpp
)

if (FSO_BUILD_WITH_VULKAN)
	add_file_folder("Graphics\\\\Vulkan"
		graphics/vulkan/test_vulkan_bindless.cpp
		graphics/vulkan/test_vulkan_light_grid.cpp
		graphics/vulkan/test_vulkan_pipeline_cache.cpp
		graphics/vulkan/test_vulkan_post_processing.cpp
		graphics/vulkan/test_vulkan_raytracing.cpp
	)
endif()

add_file_folder("IffDefs"
    iff_defs/test_iff_accessibility.cpp
)

add_file_folder("Io"
    io/test_mouse.cpp
)

add_file_folder("Math"
    math/test_vecmat.cpp
)

add_file_folder("menuui"
    menuui/test_intel_parse.cpp
)

add_file_folder("mission"
    mission/test_briefing_move_list.cpp
    mission/test_campaign_store.cpp
)

add_file_folder("missioneditor"
    missioneditor/test_common.cpp
    missioneditor/test_mission_identity.cpp
    missioneditor/test_object_bounds.cpp
)

add_file_folder("missionui"
    missionui/test_chatbox.cpp
)

add_file_folder("mod"
    mod/test_mod_table.cpp
)

add_file_folder("model"
    model/test_modelread.cpp
    model/test_modelrender_material.cpp
)

add_file_folder("network"
    network/test_multi_lua.cpp
    network/test_multi_obj.cpp
    network/test_multi_sexp.cpp
    network/test_multiutil.cpp
    network/test_psnet2.cpp
)

add_file_folder("Options"
    options/test_options_manager.cpp
)

add_file_folder("OSAPI"
    osapi/test_osregistry.cpp
)

add_file_folder("Parse"
    parse/test_parselo.cpp
    parse/test_replace.cpp
    parse/test_sexp_list_check.cpp
    parse/test_sexp_references.cpp
)

add_file_folder("Pilotfile"
    pilotfile/csg.cpp
    pilotfile/plr.cpp
)

add_file_folder("Scripting"
    scripting/ade_args.cpp
    scripting/doc_parser.cpp
    scripting/require.cpp
    scripting/script_state.cpp
    scripting/ScriptingTestFixture.h
    scripting/ScriptingTestFixture.cpp
)

add_file_folder("Scripting\\\\API"
    scripting/api/async.cpp
    scripting/api/base.cpp
    scripting/api/bitops.cpp
    scripting/api/enums.cpp
    scripting/api/hookvars.cpp
    scripting/api/shipclass.cpp
)

add_file_folder("Scripting\\\\Lua"
    scripting/lua/Args.cpp
    scripting/lua/Convert.cpp
    scripting/lua/Function.cpp
    scripting/lua/Reference.cpp
    scripting/lua/Table.cpp
    scripting/lua/TestUtil.h
    scripting/lua/Thread.cpp
    scripting/lua/Util.cpp
    scripting/lua/Value.cpp
)

add_file_folder("Ship"
    ship/ship_info.cpp
    ship/test_bank_allows_weapon.cpp
)

add_file_folder("Starfield"
    starfield/test_sun_disc.cpp
)

add_file_folder("Test Util"
    util/FSTestFixture.cpp
    util/FSTestFixture.h
    util/test_util.h
)

add_file_folder("Nebula"
    nebula/test_poof_overdraw.cpp
)

add_file_folder("Tracing"
    tracing/test_frame_profiler.cpp
)

add_file_folder("Utils"
    utils/HeapAllocatorTest.cpp
    utils/test_encoding.cpp
    utils/test_unicode.cpp
)

add_file_folder("Weapon"
    weapon/weapons.cpp
)
