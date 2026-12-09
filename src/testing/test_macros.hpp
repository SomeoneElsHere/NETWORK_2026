#pragma once

#include <iostream>
#include <string>

using namespace std;

/// A line of text entered by the user
static string input;

/// The return code indicating which step went wrong
static int ret_code;

#define PROMPT(msg) input.clear(); \
                    cout << msg; \
                    getline(cin, input);

// No try-finally, no easy gotos, so this is what I'm left with.
#define STEP_BEGIN(step) if(!(step)) {
#define STEP_BEGIN_W_ERRNO(step, error_code) if(!(step.store_errno_at(error_code))) {
#define STEP_BEGIN_EXPECT_W_ERRNO(step, expected_value, error_code) if(!(step.store_errno_at(error_code)).if_matches_without_error(expected_value)) {
#define STEP_END return ret_code; } ret_code ++;
#define STEP_END_DEC return ret_code; } ret_code --;
#define STEP_END_NOINC return ret_code; }