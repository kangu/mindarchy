cmake_minimum_required(VERSION 3.21)

if(NOT DEFINED HANDOFF_SKILL_ROOT)
    message(FATAL_ERROR "HANDOFF_SKILL_ROOT must point to skills/mindarchy-handoff")
endif()

file(READ "${HANDOFF_SKILL_ROOT}/schema/handoff-v1.schema.json" schema)
string(JSON protocol GET "${schema}" properties protocol const)
if(NOT protocol STREQUAL "mindarchy.handoff.v1")
    message(FATAL_ERROR "Unexpected handoff protocol: ${protocol}")
endif()

set(expected_types
    session.started
    session.progress
    session.completed
    session.cancelled)
string(JSON type_count LENGTH "${schema}" properties type enum)
if(NOT type_count EQUAL 4)
    message(FATAL_ERROR "Expected four handoff event types, got ${type_count}")
endif()
set(actual_types)
foreach(index RANGE 0 3)
    string(JSON type GET "${schema}" properties type enum ${index})
    list(APPEND actual_types "${type}")
endforeach()
list(SORT expected_types)
list(SORT actual_types)
if(NOT actual_types STREQUAL expected_types)
    message(FATAL_ERROR "Unexpected handoff event types: ${actual_types}")
endif()

string(JSON max_nodes GET "${schema}" properties nodes maxItems)
if(NOT max_nodes EQUAL 128)
    message(FATAL_ERROR "Expected nodes.maxItems to be 128, got ${max_nodes}")
endif()
string(JSON additional_properties GET "${schema}" additionalProperties)
if(NOT additional_properties STREQUAL "OFF")
    message(FATAL_ERROR "Handoff schema must reject unknown properties")
endif()

string(JSON required_count LENGTH "${schema}" required)
set(required_fields)
foreach(index RANGE 0 ${required_count})
    if(index LESS required_count)
        string(JSON field GET "${schema}" required ${index})
        list(APPEND required_fields "${field}")
    endif()
endforeach()
foreach(field IN ITEMS sessionId eventId sequence)
    if(NOT field IN_LIST required_fields)
        message(FATAL_ERROR "Handoff schema must require ${field}")
    endif()
endforeach()

file(READ "${HANDOFF_SKILL_ROOT}/SKILL.md" skill)
foreach(contract_text IN ITEMS
        "Never claim delivery unless the sender reports `delivered`"
        "flush --document DOCUMENT_ID"
        "Do not send one update per command")
    string(FIND "${skill}" "${contract_text}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "SKILL.md is missing required text: ${contract_text}")
    endif()
endforeach()

message(STATUS "Handoff protocol contract checks passed")
