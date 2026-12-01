#include "MoveTable.h"

#include "Game/Scr/ScrStateNames.h"

#include <algorithm>
#include <cctype>

namespace
{
	std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	std::string Trim(const std::string& s)
	{
		size_t b = 0;
		size_t e = s.size();
		while (b < e && std::isspace(static_cast<unsigned char>(s[b])))
			++b;
		while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
			--e;
		return s.substr(b, e - b);
	}

	bool StartsWith(const std::string& s, const std::string& prefix)
	{
		return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
	}

	bool IsButton(char c) { return c == 'a' || c == 'b' || c == 'c' || c == 'd'; }
	bool IsDigit(char c) { return c >= '1' && c <= '9'; }

	// Universal moves, by normalized notation. Only used when the character has the state
	// (or when no state list is available at all).
	struct Alias
	{
		const char* notation; // normalized
		const char* states;   // '/'-separated
	};
	const Alias kAliases[] = {
		{ "bc",             "NmlAtkThrow" },
		{ "5bc",            "NmlAtkThrow" },
		{ "6bc",            "NmlAtkThrow" },
		{ "throw",          "NmlAtkThrow" },
		{ "4bc",            "NmlAtkBackThrow" },
		{ "backthrow",      "NmlAtkBackThrow" },
		{ "jbc",            "NmlAtkAirThrow" },
		{ "airthrow",       "NmlAtkAirThrow" },
		{ "ab",             "NmlAtkGuardCrush" },
		{ "ct",             "NmlAtkGuardCrush" },
		{ "crushtrigger",   "NmlAtkGuardCrush" },
		{ "6ab",            "NmlAtkDeadAngle" },
		{ "ca",             "NmlAtkDeadAngle" },
		{ "counterassault", "NmlAtkDeadAngle" },
		{ "ea",             "NmlAtkExcite" },
		{ "exceedaccel",    "NmlAtkExcite" },
	};

	// The way a player writes each universal move, for NotationFor. kAliases holds normalized
	// text ("jbc"), which resolves but is not what anybody types.
	struct WrittenAlias
	{
		const char* state;
		const char* notation;
	};
	const WrittenAlias kWrittenAliases[] = {
		{ "NmlAtkThrow",      "B+C" },
		{ "NmlAtkBackThrow",  "4B+C" },
		{ "NmlAtkAirThrow",   "j.B+C" },
		{ "NmlAtkGuardCrush", "A+B" },
		{ "NmlAtkDeadAngle",  "6A+B" },
		{ "NmlAtkExcite",     "EA" },
	};

	// Steps that are movement, not attacks: AutoPass. Overdrive activation is here too: it does
	// not hit.
	const char* const kAutoPass[] = {
		"jc", "sjc", "hjc", "djc", "dj", "sj", "hj", "j", "jump", "tk",
		"land", "landing", "dl", "delay",
		"dash", "66", "microdash", "md", "ad", "airdash", "j66", "backdash", "44", "bd", "walk",
		"od", "abcd", "overdrive",
	};

	// "j.", "j", "sj.", "dj.", "hj." in front of an attack all mean "in the air". Only taken off
	// when a direction number follows, so "jc" (jump cancel) is never read as j + C.
	bool StripAirPrefix(std::string& n)
	{
		const char* prefixes[] = { "sj", "dj", "hj", "j" };
		for (const char* p : prefixes)
		{
			const std::string prefix(p);
			if (StartsWith(n, prefix) && n.size() > prefix.size() && IsDigit(n[prefix.size()]))
			{
				n.erase(0, prefix.size());
				return true;
			}
		}
		return false;
	}

	// Normalized "2a" / "j5c" / "5aa" / "5d2nd" -> "NmlAtk2A" / "NmlAtkAIR5C" / ... or "".
	std::string NormalStateFor(const std::string& normalized)
	{
		std::string n = normalized;
		const bool air = StripAirPrefix(n);

		std::string suffix;
		const struct { const char* text; const char* state; } quals[] = {
			{ "2nd", "_2nd" }, { "3rd", "_3rd" },
		};
		for (const auto& q : quals)
		{
			const std::string t(q.text);
			if (n.size() > t.size() && n.compare(n.size() - t.size(), t.size(), t) == 0)
			{
				n.resize(n.size() - t.size());
				suffix = q.state;
				break;
			}
		}

		// An attack always has its direction number: 5A, 2B, j.5C. "A" on its own is not read
		// as one. ("j.C" is: Resolve adds the 5 first, see WithImpliedFive.)
		if (n.empty() || !IsDigit(n[0]))
			return std::string();
		const std::string dir(1, n[0]);
		const std::string buttons = n.substr(1);
		const bool oneButton = buttons.size() == 1 && IsButton(buttons[0]);
		const bool doubled = buttons.size() == 2 && IsButton(buttons[0]) && buttons[0] == buttons[1];
		if (!oneButton && !doubled)
			return std::string();

		std::string upper = buttons;
		for (char& c : upper)
			c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
		return std::string("NmlAtk") + (air ? "AIR" : "") + dir + upper + suffix;
	}

	// 236D, 623C, j.214B, 632146D, [4]6D, 41236C: two or more direction digits before the
	// buttons, or a charge bracket.
	bool LooksLikeSpecial(const std::string& raw)
	{
		if (raw.find('[') != std::string::npos)
			return true;
		std::string n = MoveTable::Normalize(raw);
		StripAirPrefix(n);
		size_t digits = 0;
		while (digits < n.size() && IsDigit(n[digits]))
			++digits;
		return digits >= 2 && digits < n.size() && IsButton(n[digits]);
	}

	// "j.B" is j.5B: a jumping attack may leave out the 5. Only with the dot ("sj.B", "dj.B"
	// too), so "jc" stays a jump cancel, and only in the air: a ground "B" is still not a move.
	std::string WithImpliedFive(const std::string& text)
	{
		const std::string lower = Lower(text);
		for (const char* p : { "sj.", "dj.", "hj.", "j." })
		{
			const std::string prefix(p);
			if (!StartsWith(lower, prefix))
				continue;
			const std::string rest = Trim(text.substr(prefix.size()));
			if (rest.size() == 1 && IsButton(static_cast<char>(std::tolower(static_cast<unsigned char>(rest[0])))))
				return text.substr(0, prefix.size()) + "5" + rest;
			return text;
		}
		return text;
	}

	// Like Normalize but keeps '.', so "jc" stays apart from anything with a dot in it.
	// A trailing '.' ("dl.") is dropped.
	std::string AutoPassKey(const std::string& text)
	{
		std::string out;
		for (char c : text)
		{
			const unsigned char u = static_cast<unsigned char>(c);
			if (std::isspace(u) || c == '+')
				continue;
			out += static_cast<char>(std::tolower(u));
		}
		while (!out.empty() && out.back() == '.')
			out.pop_back();
		return out;
	}

	std::vector<std::string> SplitAlternatives(const std::string& text)
	{
		std::vector<std::string> out;
		size_t start = 0;
		while (start <= text.size())
		{
			size_t slash = text.find('/', start);
			if (slash == std::string::npos)
				slash = text.size();
			const std::string part = Trim(text.substr(start, slash - start));
			if (!part.empty())
				out.push_back(part);
			start = slash + 1;
		}
		return out;
	}

	bool HasQualifierSuffix(const std::string& state)
	{
		const char* suffixes[] = { "_2nd", "_3rd", "_2", "_3" };
		for (const char* s : suffixes)
		{
			const std::string suf(s);
			if (state.size() > suf.size() && state.compare(state.size() - suf.size(), suf.size(), suf) == 0)
				return true;
		}
		return false;
	}

	// Can this text stand as a step in a combo file line and come back from ComboParser as
	// the same notation? '>' and '|' split it, '#' at the start of a line makes it a comment,
	// and a trailing '-' or '=' is taken for the tail of a "->" arrow.
	bool IsSafeStepText(const std::string& text)
	{
		if (text.empty() || text != Trim(text) || text[0] == '#')
			return false;
		if (text.find_first_of(">|\r\n") != std::string::npos)
			return false;
		if (text.back() == '-' || text.back() == '=')
			return false;
		const std::string lower = Lower(text);
		return !StartsWith(lower, "combo:") && !StartsWith(lower, "note:");
	}
}

std::string MoveTable::DisplayName(const std::string& state)
{
	const std::string air = "NmlAtkAIR";
	if (StartsWith(state, air) && state.size() >= air.size() + 2
		&& IsDigit(state[air.size()]) && std::isupper(static_cast<unsigned char>(state[air.size() + 1])))
	{
		// NmlAtkAIR5C -> j.5C, NmlAtkAIR2C -> j.2C, NmlAtkAIR5D_2nd -> j.5D (2nd)
		const std::string decoded = ScrStateNames::Display("NmlAtk" + state.substr(air.size()));
		return "j." + decoded;
	}
	return ScrStateNames::Display(state);
}

std::string MoveTable::Normalize(const std::string& text)
{
	std::string out;
	for (char c : text)
	{
		const unsigned char u = static_cast<unsigned char>(c);
		if (std::isspace(u) || c == '+' || c == '.' || c == '(' || c == ')' || c == '_' || c == '-')
			continue;
		out += static_cast<char>(std::tolower(u));
	}
	return out;
}

void MoveTable::SetStates(const std::vector<std::string>& stateNames, const std::vector<std::string>& cancelTargets)
{
	m_states.clear();
	m_stateList.clear();
	m_byDisplay.clear();
	m_cancelTargets.clear();

	for (const std::string& name : stateNames)
	{
		if (name.empty() || !m_states.emplace(Lower(name), name).second)
			continue;
		m_stateList.push_back(name);
		// Our display form only: ScrStateNames shows NmlAtkAIR5C as "j.C", which would let a
		// numberless "j.C" (or "jc") resolve to it.
		m_byDisplay[Normalize(DisplayName(name))].push_back(name);
	}
	for (const std::string& target : cancelTargets)
		m_cancelTargets.insert(Lower(target));
}

namespace
{
	// moveInput values. Motions are the game's motion table (0x9F5A00) from entry 172 on; the
	// buttons are the "pressed within 5 frames" codes (22 = 0x16 = C, see
	// docs/Research/TriggerTimingInvestigation.md). Both public BBCF databases (bbscript,
	// bbtools) agree on every value here. Values they disagree on (632146: 182, 248 or 249)
	// and release/hold buttons are left out on purpose: such a move gets no notation and can
	// be mapped in the moves file instead.
	struct InputName
	{
		unsigned int value;
		const char* text;
		bool button;
	};
	const InputName kInputNames[] = {
		{ 4, "A", true }, { 13, "B", true }, { 22, "C", true }, { 31, "D", true },
		{ 172, "236", false }, { 173, "623", false }, { 174, "214", false }, { 175, "41236", false },
		{ 176, "421", false }, { 177, "63214", false }, { 178, "236236", false }, { 179, "214214", false },
		{ 186, "22", false }, { 189, "[2]8", false },
	};

	const unsigned int kTypeSpecial = 2;
	const unsigned int kTypeDistortion = 0x606;
	const unsigned int kTypeAstral = 0x607;

	// A normal's type: high byte = button 1..4 (A..D), low byte = direction 0..8 on the ground
	// (numpad 1..9) or 9..17 in the air.
	bool IsNormalType(unsigned int type)
	{
		const unsigned int button = type >> 8;
		return button >= 1 && button <= 4 && (type & 0xFF) <= 17;
	}

	bool IsAttackType(unsigned int type)
	{
		return type == kTypeSpecial || type == kTypeDistortion || type == kTypeAstral || IsNormalType(type);
	}
}

std::string MoveTable::NotationFromRegistration(unsigned int type, const std::vector<unsigned int>& inputs)
{
	if (IsNormalType(type))
	{
		const unsigned int direction = type & 0xFF;
		std::string notation = direction >= 9 ? "j." : "";
		notation += static_cast<char>('1' + direction % 9);
		notation += "ABCD"[(type >> 8) - 1];
		return notation;
	}
	if (type != kTypeSpecial && type != kTypeDistortion && type != kTypeAstral)
		return std::string();

	std::string motion;
	std::string buttons;
	for (unsigned int value : inputs)
	{
		const InputName* found = nullptr;
		for (const InputName& name : kInputNames)
		{
			if (name.value == value)
				found = &name;
		}
		if (!found)
			return std::string(); // an input we cannot name: better no notation than a wrong one
		if (found->button)
			buttons += (buttons.empty() ? "" : "+") + std::string(found->text);
		else
			motion += found->text;
	}
	// A special always has a button; without one this is not a registration we understand.
	return buttons.empty() ? std::string() : motion + buttons;
}

void MoveTable::SetRegisteredMoves(const std::vector<RegisteredMove>& moves)
{
	m_registeredByNotation.clear();
	m_registeredNotation.clear();
	m_registeredMoves.clear();
	m_sharedMoves.clear();
	m_registeredLines.clear();
	m_registeredTotal = 0;

	for (const RegisteredMove& move : moves)
	{
		if (move.name.empty() || !IsAttackType(move.type))
			continue; // walks, dashes and jumps are registered too; they are not attacks
		++m_registeredTotal;

		const std::string name = Canonical(move.name);
		const std::string lower = Lower(name);
		m_registeredMoves.insert(lower);

		std::string notation = NotationFromRegistration(move.type, move.inputs);
		// A normal-type registration only names a move the state-name decoding does not already
		// cover. NmlAtk5C is 5C either way; and a throw or Crush Trigger registered under a button
		// type must not take "5B" or "5C" away from the real normal.
		if (!notation.empty() && IsNormalType(move.type))
		{
			const bool decodedByName = ScrStateNames::Categorize(name) == ScrStateNames::Category::Normal;
			const bool slotTaken = m_states.count(Lower(NormalStateFor(Normalize(notation)))) > 0;
			if (decodedByName || slotTaken)
				notation.clear();
		}

		if (notation.empty())
		{
			if (!IsNormalType(move.type))
			{
				std::string raw;
				for (unsigned int value : move.inputs)
					raw += (raw.empty() ? "" : " ") + std::to_string(value);
				m_registeredLines.push_back("? = " + name + "   (inputs not recognised: " + raw + ")");
			}
			continue;
		}

		std::vector<std::string>& states = m_registeredByNotation[Normalize(notation)];
		if (std::find(states.begin(), states.end(), name) == states.end())
			states.push_back(name);
		m_registeredLines.push_back(notation + " = " + name);

		auto existing = m_registeredNotation.find(lower);
		if (existing == m_registeredNotation.end())
		{
			m_registeredNotation[lower] = notation;
		}
		else if (Normalize(existing->second) != Normalize(notation))
		{
			// The same move under another input (1D..9D all placing a summon). Show it by its
			// neutral version, 5D or j.5D, when there is one.
			m_sharedMoves.insert(lower);
			const bool neutral = IsNormalType(move.type) && (move.type & 0xFF) % 9 == 4;
			if (neutral)
				existing->second = notation;
		}
	}
}

std::vector<int> MoveTable::SetUserMappings(const std::string& fileText)
{
	m_user.clear();
	m_userStates.clear();
	m_userNotation.clear();
	std::vector<int> badLines;

	int lineNumber = 0;
	size_t pos = 0;
	while (pos <= fileText.size())
	{
		size_t eol = fileText.find('\n', pos);
		if (eol == std::string::npos)
			eol = fileText.size();
		std::string line = Trim(fileText.substr(pos, eol - pos));
		pos = eol + 1;
		++lineNumber;

		if (lineNumber == 1 && line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF)
			line = Trim(line.substr(3)); // UTF-8 BOM
		if (line.empty() || line[0] == '#')
			continue;

		const size_t eq = line.find('=');
		const std::string lhs = eq == std::string::npos ? std::string() : Normalize(line.substr(0, eq));
		const std::vector<std::string> rhs = eq == std::string::npos
			? std::vector<std::string>() : SplitAlternatives(line.substr(eq + 1));
		if (lhs.empty() || rhs.empty())
		{
			badLines.push_back(lineNumber);
			continue;
		}

		const std::string written = Trim(line.substr(0, eq));
		std::vector<std::string>& states = m_user[lhs];
		for (const std::string& s : rhs)
		{
			const std::string canonical = Canonical(s);
			states.push_back(canonical);
			m_userStates.insert(Lower(canonical));
			m_userNotation.emplace(Lower(canonical), written); // the first line naming it wins
		}
	}
	return badLines;
}

std::string MoveTable::Canonical(const std::string& name) const
{
	auto it = m_states.find(Lower(name));
	return it == m_states.end() ? name : it->second;
}

std::vector<std::string> MoveTable::KeysFor(const std::string& text, bool& outFound) const
{
	outFound = true;
	const std::string n = Normalize(text);

	// 1. The player's own mapping wins over everything.
	auto user = m_user.find(n);
	if (user != m_user.end())
		return user->second;

	// 2. A state name written as is.
	auto state = m_states.find(Lower(Trim(text)));
	if (state != m_states.end())
		return { state->second };

	// 2b. The character's own move list: "236A" is whatever the script registers as 236 + A.
	// A ground and an air version registered with the same inputs both count, since what the
	// air/ground condition value means is not known yet; "j.236A" is read the same way.
	auto registered = m_registeredByNotation.find(n);
	if (registered == m_registeredByNotation.end())
	{
		std::string ground = n;
		if (StripAirPrefix(ground))
			registered = m_registeredByNotation.find(ground);
	}
	if (registered != m_registeredByNotation.end())
		return registered->second;

	// 3. Direction + button.
	const std::string normal = NormalStateFor(n);
	if (!normal.empty())
	{
		outFound = m_states.empty() || m_states.count(Lower(normal)) > 0;
		return { Canonical(normal) };
	}

	// 4. Universal moves.
	for (const Alias& alias : kAliases)
	{
		if (n == alias.notation)
		{
			std::vector<std::string> keys;
			for (const std::string& s : SplitAlternatives(alias.states))
			{
				if (m_states.empty() || m_states.count(Lower(s)))
					keys.push_back(Canonical(s));
			}
			if (keys.empty())
			{
				outFound = false;
				return SplitAlternatives(alias.states);
			}
			return keys;
		}
	}

	// 5. A state's display name ("Gauntlet Hades").
	auto byDisplay = m_byDisplay.find(n);
	if (byDisplay != m_byDisplay.end())
		return byDisplay->second;

	outFound = false;
	return {};
}

ResolvedStep MoveTable::Resolve(const std::string& notation, const std::string& matchKey) const
{
	const std::string written = Trim(notation);

	// [Bomb]: a whole step in square brackets is optional text. Only the whole step: "[4]6D"
	// (a charge input) does not end in ']', so it is still a move.
	if (matchKey.empty() && written.size() >= 2 && written.front() == '[' && written.back() == ']')
	{
		ResolvedStep step;
		step.display = written;
		step.match = StepMatch::AutoPass;
		return step;
	}

	// dl.5C / dl. 5C / delay 5C: the delay is for the reader; only the move is checked. "dl."
	// on its own stays a movement step.
	std::string core = written;
	std::string prefix;
	const std::string lower = Lower(written);
	for (const char* p : { "delay ", "dl.", "dl " })
	{
		const std::string delay(p);
		if (StartsWith(lower, delay) && !Trim(written.substr(delay.size())).empty())
		{
			prefix = written.substr(0, delay.size());
			core = Trim(written.substr(delay.size()));
			break;
		}
	}

	// 3C(1): how many hits the move must land. Only a number counts, so "5D (2nd)" is still
	// read as the move it names.
	int hitLimit = 0;
	std::string suffix;
	const size_t open = core.rfind('(');
	if (!core.empty() && core.back() == ')' && open != std::string::npos && open > 0)
	{
		const std::string inside = Trim(core.substr(open + 1, core.size() - open - 2));
		bool digits = !inside.empty() && inside.size() <= 2;
		for (char ch : inside)
			digits = digits && ch >= '0' && ch <= '9';
		if (digits && std::stoi(inside) > 0)
		{
			hitLimit = std::stoi(inside);
			suffix = core.substr(open);
			core = Trim(core.substr(0, open));
		}
	}

	// j.C -> j.5C, unless the moves file maps "j.C" itself.
	if (m_user.count(Normalize(core)) == 0)
		core = WithImpliedFive(core);
	ResolvedStep step = ResolveCore(core, matchKey);
	step.hitLimit = step.match == StepMatch::Exact || step.match == StepMatch::AnySpecial
		|| step.match == StepMatch::AnyMove ? hitLimit : 0;
	// Shown as written, except that a state name written as the move shows as the move
	// ("dl.NmlAtk2A" -> "dl.2A").
	step.display = step.display != core ? prefix + step.display + suffix : written;
	return step;
}

ResolvedStep MoveTable::ResolveCore(const std::string& notation, const std::string& matchKey) const
{
	ResolvedStep step;
	step.display = notation;

	// A state name written as the step shows as the move ("NmlAtk2A" -> "2A").
	if (matchKey.empty())
	{
		auto state = m_states.find(Lower(Trim(notation)));
		if (state != m_states.end())
			step.display = DisplayName(state->second);
		else if (StartsWith(Trim(notation), "NmlAtk") || StartsWith(Trim(notation), "CmnAct"))
			step.display = DisplayName(Trim(notation));
	}

	if (matchKey == "-")
	{
		step.match = StepMatch::AutoPass;
		return step;
	}

	if (!matchKey.empty())
	{
		// Explicit key: each '/' alternative may itself be a state name or notation.
		step.match = StepMatch::Exact;
		for (const std::string& alt : SplitAlternatives(matchKey))
		{
			bool found = false;
			std::vector<std::string> keys = KeysFor(alt, found);
			if (keys.empty())
				keys.push_back(alt); // unknown name: trust what was written
			if (!found && HasStates())
				step.notInMoveList = true;
			step.keys.insert(step.keys.end(), keys.begin(), keys.end());
		}
		return step;
	}

	// Movement words are checked before state lookup so "dash" is not taken for a state name,
	// unless the player mapped the word themselves.
	if (!m_user.count(Normalize(notation)))
	{
		const std::string key = AutoPassKey(notation);
		for (const char* word : kAutoPass)
		{
			if (key == word)
			{
				step.match = StepMatch::AutoPass;
				return step;
			}
		}
	}

	bool found = false;
	step.keys = KeysFor(notation, found);
	if (!step.keys.empty())
	{
		step.match = StepMatch::Exact;
		step.notInMoveList = !found && HasStates();
		for (const std::string& key : step.keys)
			step.directionUnchecked |= m_sharedMoves.count(Lower(key)) > 0;
		return step;
	}

	step.match = LooksLikeSpecial(notation) ? StepMatch::AnySpecial : StepMatch::AnyMove;
	return step;
}

bool MoveTable::ResolvesExactlyTo(const std::string& notation, const std::string& state) const
{
	if (!IsSafeStepText(notation))
		return false;
	const ResolvedStep step = Resolve(notation, "");
	if (step.match != StepMatch::Exact)
		return false;
	const std::string lower = Lower(state);
	for (const std::string& key : step.keys)
	{
		if (Lower(key) == lower)
			return true;
	}
	return false;
}

std::string MoveTable::NotationFor(const std::string& state) const
{
	const std::string canonical = Canonical(state);
	const std::string lower = Lower(canonical);

	// Candidates in order of preference; the first that resolves back to the state wins. Each
	// is checked rather than trusted because the resolution order can hand the text to
	// something else (a moves-file line "2C = Skill1" takes "2C" away from NmlAtk2C).
	std::vector<std::string> candidates;
	auto user = m_userNotation.find(lower);
	if (user != m_userNotation.end())
		candidates.push_back(user->second);
	auto registered = m_registeredNotation.find(lower);
	if (registered != m_registeredNotation.end())
		candidates.push_back(registered->second);
	for (const WrittenAlias& alias : kWrittenAliases)
	{
		if (Lower(alias.state) == lower)
			candidates.push_back(alias.notation);
	}
	// A normal's display form is its notation (5C, j.5C, 5D (2nd)). A special's display form
	// is only its name split up ("Stand Drive"), so it is not offered: the raw name is clearer
	// about what it is, and is what the moves file needs.
	if (ScrStateNames::Categorize(canonical) == ScrStateNames::Category::Normal)
		candidates.push_back(DisplayName(canonical));
	candidates.push_back(canonical);

	for (const std::string& candidate : candidates)
	{
		if (ResolvesExactlyTo(candidate, canonical))
			return candidate;
	}
	return canonical;
}

bool MoveTable::IsSpecial(const std::string& state) const
{
	return ScrStateNames::Categorize(state) == ScrStateNames::Category::Special;
}

bool MoveTable::IsUserMapped(const std::string& state) const
{
	return m_userStates.count(Lower(state)) > 0;
}

bool MoveTable::IsMoveStart(const std::string& state, const std::string& previous,
	const std::vector<ResolvedStep>& steps) const
{
	const std::string lower = Lower(state);

	// Anything a step names explicitly, or the player mapped, is a move of its own.
	for (const ResolvedStep& step : steps)
	{
		if (step.match != StepMatch::Exact)
			continue;
		for (const std::string& key : step.keys)
		{
			if (Lower(key) == lower)
				return true;
		}
	}
	if (m_userStates.count(lower))
		return true;
	// The script registers it as a move with its own input, so entering it is a new move even
	// straight out of a special (StandDrive -> Assault_A).
	if (m_registeredMoves.count(lower))
		return true;

	switch (ScrStateNames::Categorize(state))
	{
	case ScrStateNames::Category::Normal:
		// NmlAtk5D_2nd is the automatic second part of 5D, unless the script lists it as
		// something you cancel into (then it is its own input).
		return !HasQualifierSuffix(state) || m_cancelTargets.count(lower) > 0;

	case ScrStateNames::Category::Common:
		return false; // standing, jumping, dashing, landing: not an attack

	case ScrStateNames::Category::Special:
		break;
	}

	if (m_cancelTargets.count(lower))
		return true;
	if (previous.empty())
		return true;

	switch (ScrStateNames::Categorize(previous))
	{
	case ScrStateNames::Category::Common:
		return true; // a special out of neutral
	case ScrStateNames::Category::Normal:
		// A normal cancelled into a special starts it; a throw handing over to its hit
		// state (NmlAtkThrow -> ThrowExe) does not.
		return Lower(previous).find("throw") == std::string::npos;
	case ScrStateNames::Category::Special:
		return false; // a special's own later states (Skill1 -> Skill1Exe)
	}
	return false;
}
