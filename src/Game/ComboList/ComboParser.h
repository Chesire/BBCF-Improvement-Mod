#pragma once
// Plain C++ (no Win32, no ImGui) so the combo file format can be tested on its own.
//
// File format, one combo file per character (BBCF_IM\Combos\<Character>.txt):
//
//   # A line starting with # is a comment.
//   category: Midscreen
//   combo: Midscreen BnB
//   note: Any line starting with "note:" is shown under the combo name.
//   5B > 5C > 2C
//   6A > 236D
//
// - "combo:" starts a new combo. Everything after it is the combo's name.
// - "category: <name>" puts the combos after it in that category, until the next
//   "category:" line ("category:" on its own goes back to none). The window's combo list
//   groups by it. The same category may appear more than once in a file.
// - Every other non-empty line is a list of steps separated by '>'. A combo may spread its
//   steps over as many lines as you like. "->" works as a separator too.
// - A step may carry a match key after a '|', e.g. "5B | NmlAtk5B", to override what the
//   step accepts. "A/B" accepts either, and "-" makes the step auto-pass. Usually not needed:
//   MoveTable works the states out from the notation. See MoveTable.h.
// - The keywords are case-insensitive.

#include <string>
#include <vector>

struct ComboStep
{
	std::string notation; // what the player reads, e.g. "5B"
	std::string matchKey; // optional text after '|'; reserved for hit tracking
};

struct Combo
{
	std::string name;
	std::string category; // "" when the combo comes before any "category:" line
	std::vector<std::string> notes;
	std::vector<ComboStep> steps;
};

struct ComboFileIssue
{
	int line; // 1-based line number in the file
	std::string message;
};

// Combos of one category, in file order. See ComboParser::GroupByCategory.
struct ComboGroup
{
	std::string category;        // "" for combos without one
	std::vector<size_t> combos;  // indices into the combo list
};

namespace ComboParser
{
	// Parses the whole file text. Never throws; problems are reported in outIssues and the
	// parser keeps going so one bad line does not hide every other combo in the file.
	void Parse(const std::string& text, std::vector<Combo>& outCombos, std::vector<ComboFileIssue>& outIssues);

	// Groups combos by category for the window's list: combos without a category first, then
	// each category in the order it first appears. Category names match case-insensitively
	// (the first spelling is kept), so "Corner" further down the file joins "corner".
	std::vector<ComboGroup> GroupByCategory(const std::vector<Combo>& combos);
}
