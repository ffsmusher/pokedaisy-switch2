# Called once by CI, then checked by the JIT and interpreter configurations.
function(pd_apply_nx2 directory name)
    set(patch "${CMAKE_CURRENT_LIST_DIR}/${name}.patch")
    execute_process(COMMAND git -c core.autocrlf=false apply --reverse --check "${patch}"
        WORKING_DIRECTORY "${directory}" RESULT_VARIABLE applied ERROR_QUIET)
    if(NOT applied EQUAL 0)
        execute_process(COMMAND git -c core.autocrlf=false apply "${patch}"
            WORKING_DIRECTORY "${directory}" RESULT_VARIABLE result ERROR_VARIABLE error)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "Cannot apply ${name}: ${error}")
        endif()
    endif()
endfunction()
pd_apply_nx2("${MELONDS_DIR}" nx2-core)
pd_apply_nx2("${CMAKE_CURRENT_LIST_DIR}/../.." nx2-host)
