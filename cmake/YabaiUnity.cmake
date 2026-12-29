# Language server support. A source the unity build includes is parsed with
# everything the compiler has seen before it: the prelude of the file that
# includes it, then that file's text up to the #include, with the conditionals
# still open closed at the end. A source that includes further sources is
# their unity file in turn. The target is never built.
#
# Only sources below the calling CMakeLists.txt count, each once: a test that
# includes a daemon source must not replace that source's own prelude.
#
# The text is handled as one string: a list of lines would split at
# semicolons and merge lines around an unbalanced bracket.
function(yabai_unity_sources unity_file target prelude_var depth)
    # Read before this call sets a variable of the same name for its own
    # sources.
    set(inherited "${${prelude_var}}")
    file(READ ${unity_file} content)
    get_filename_component(unity_dir ${unity_file} DIRECTORY)
    string(REGEX MATCHALL "(^|\n)#include \"[^\"\n]+\\.[cm]\"" includes "${content}")
    if(NOT includes)
        return()
    endif()

    # The language of the outermost file, which the calls below inherit.
    if(unity_file MATCHES "\\.m$")
        set(yabai_unity_language OBJC)
    elseif(NOT DEFINED yabai_unity_language)
        set(yabai_unity_language C)
    endif()

    # A renamed or removed source would otherwise stay in the build graph, and
    # Ninja stops at the missing file until CMake runs again; an edit before a
    # nested include changes that include's prelude.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${unity_file})

    foreach(include IN LISTS includes)
        string(REGEX REPLACE "^\n?#include \"([^\"]+)\"$" "\\1" name "${include}")
        get_filename_component(source ${unity_dir}/${name} ABSOLUTE)
        get_target_property(known ${target} SOURCES)
        string(FIND "${source}" "${CMAKE_CURRENT_SOURCE_DIR}/" below)
        if(NOT below EQUAL 0 OR NOT EXISTS ${source} OR source IN_LIST known)
            continue()
        endif()
        string(FIND "\n${content}" "\n#include \"${name}\"" position)
        string(SUBSTRING "${content}" 0 ${position} before)

        # Quoted includes resolve next to the file first; the prelude lives in
        # the build directory, so it names them by absolute path.
        string(REGEX MATCHALL "(^|\n)#include \"[^\"\n]+\"" quoted "${before}")
        foreach(line IN LISTS quoted)
            string(REGEX REPLACE "^\n?#include \"([^\"]+)\"$" "\\1" path "${line}")
            if(EXISTS ${unity_dir}/${path})
                get_filename_component(absolute ${unity_dir}/${path} ABSOLUTE)
                string(REPLACE "#include \"${path}\"" "#include \"${absolute}\"" before "${before}")
            endif()
        endforeach()

        # A source included inside a conditional, such as one payload per
        # architecture, would leave its prelude unterminated.
        string(REGEX MATCHALL "(^|\n)[ \t]*#[ \t]*if" opened "${before}")
        string(REGEX MATCHALL "(^|\n)[ \t]*#[ \t]*endif" closed "${before}")
        list(LENGTH opened opened)
        list(LENGTH closed closed)
        math(EXPR open "${depth} + ${opened} - ${closed}")

        file(RELATIVE_PATH id ${PROJECT_SOURCE_DIR} ${source})
        string(MAKE_C_IDENTIFIER ${id} id)
        set(header ${CMAKE_BINARY_DIR}/unity/${id}.h)
        set(source_prelude "${inherited}#line 1 \"${unity_file}\"\n${before}")
        string(REPEAT "#endif\n" ${open} closing)
        file(CONFIGURE OUTPUT ${header} CONTENT "${source_prelude}${closing}" @ONLY)
        target_sources(${target} PRIVATE ${source})
        set_source_files_properties(${source} PROPERTIES
            LANGUAGE ${yabai_unity_language}
            COMPILE_OPTIONS "-include;${header}")

        yabai_unity_sources(${source} ${target} source_prelude ${open})
    endforeach()
endfunction()
