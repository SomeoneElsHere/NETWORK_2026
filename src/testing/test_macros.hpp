#pragma once

#include <iostream>
#include <string>

using namespace std;

/// A line of text entered by the user
static string input;

#define PROMPT(msg) input.clear(); \
                    cout << msg; \
                    getline(cin, input);