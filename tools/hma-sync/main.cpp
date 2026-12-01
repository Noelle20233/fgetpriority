// SPDX-License-Identifier: GPL-2.0-only
/*
 * fgp-hma: expand HMA-OSS configuration into app-id pairs for fgetpriority.
 *
 * This is a runtime reader. It does not embed HMA-OSS preset tables or other
 * AGPL data; it only reads the config/preset-cache/package files that HMA-OSS
 * and Android already maintain on the device.
 */
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <glob.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace {

constexpr unsigned kAppMin = 10000;
constexpr unsigned kAppMax = 19999;
constexpr size_t kMaxPairs = 4096;
constexpr size_t kMaxFile = 16u * 1024u * 1024u;

const char* kGms = "com.google.android.gms";
const char* kGsf = "com.google.android.gsf";
const char* kVending = "com.android.vending";
const char* kAnydesk = "com.anydesk.anydeskandroid";

struct Json {
	enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
	bool b = false;
	std::string s;
	std::vector<Json> a;
	std::map<std::string, Json> o;

	const Json* get(const std::string& key) const
	{
		auto it = o.find(key);
		return it == o.end() ? nullptr : &it->second;
	}
};

class Parser {
public:
	Parser(const char* data, size_t size) : p_(data), e_(data + size) {}

	Json parse()
	{
		skip_bom();
		Json v = value(0);
		ws();
		if (!ok_ || p_ != e_)
			ok_ = false;
		return v;
	}

	bool ok() const { return ok_; }

private:
	const char* p_;
	const char* e_;
	bool ok_ = true;

	void ws()
	{
		while (p_ < e_ && (*p_ == ' ' || *p_ == '\t' || *p_ == '\r' || *p_ == '\n'))
			p_++;
	}

	void skip_bom()
	{
		if (e_ - p_ >= 3 && (unsigned char)p_[0] == 0xef &&
		    (unsigned char)p_[1] == 0xbb && (unsigned char)p_[2] == 0xbf)
			p_ += 3;
	}

	bool eat(char c)
	{
		ws();
		if (p_ < e_ && *p_ == c) {
			p_++;
			return true;
		}
		return false;
	}

	void fail() { ok_ = false; }

	Json value(int depth)
	{
		ws();
		if (!ok_ || depth > 64 || p_ >= e_)
			return {};
		if (*p_ == '{')
			return object(depth + 1);
		if (*p_ == '[')
			return array(depth + 1);
		if (*p_ == '"') {
			Json j;
			j.type = Json::STR;
			j.s = string();
			return j;
		}
		if (!strncmp(p_, "true", 4)) {
			p_ += 4;
			Json j;
			j.type = Json::BOOL;
			j.b = true;
			return j;
		}
		if (!strncmp(p_, "false", 5)) {
			p_ += 5;
			Json j;
			j.type = Json::BOOL;
			j.b = false;
			return j;
		}
		if (!strncmp(p_, "null", 4)) {
			p_ += 4;
			return {};
		}
		return number();
	}

	Json number()
	{
		const char* start = p_;
		while (p_ < e_ && (*p_ == '-' || *p_ == '+' || *p_ == '.' ||
				   *p_ == 'e' || *p_ == 'E' || (*p_ >= '0' && *p_ <= '9')))
			p_++;
		if (p_ == start) {
			fail();
			return {};
		}
		Json j;
		j.type = Json::NUM;
		j.s.assign(start, p_);
		return j;
	}

	Json object(int depth)
	{
		Json j;
		j.type = Json::OBJ;
		p_++; // {
		ws();
		if (eat('}'))
			return j;
		for (;;) {
			ws();
			if (p_ >= e_ || *p_ != '"') {
				fail();
				return j;
			}
			std::string key = string();
			if (!ok_ || !eat(':')) {
				fail();
				return j;
			}
			j.o.emplace(std::move(key), value(depth));
			if (!ok_)
				return j;
			if (eat('}'))
				return j;
			if (!eat(',')) {
				fail();
				return j;
			}
		}
	}

	Json array(int depth)
	{
		Json j;
		j.type = Json::ARR;
		p_++; // [
		ws();
		if (eat(']'))
			return j;
		for (;;) {
			j.a.push_back(value(depth));
			if (!ok_)
				return j;
			if (eat(']'))
				return j;
			if (!eat(',')) {
				fail();
				return j;
			}
		}
	}

	static int hex(int c)
	{
		if (c >= '0' && c <= '9') return c - '0';
		if (c >= 'a' && c <= 'f') return c - 'a' + 10;
		if (c >= 'A' && c <= 'F') return c - 'A' + 10;
		return -1;
	}

	static void utf8(std::string& out, unsigned cp)
	{
		if (cp <= 0x7f) {
			out += (char)cp;
		} else if (cp <= 0x7ff) {
			out += (char)(0xc0 | (cp >> 6));
			out += (char)(0x80 | (cp & 0x3f));
		} else if (cp <= 0xffff) {
			out += (char)(0xe0 | (cp >> 12));
			out += (char)(0x80 | ((cp >> 6) & 0x3f));
			out += (char)(0x80 | (cp & 0x3f));
		} else {
			out += (char)(0xf0 | (cp >> 18));
			out += (char)(0x80 | ((cp >> 12) & 0x3f));
			out += (char)(0x80 | ((cp >> 6) & 0x3f));
			out += (char)(0x80 | (cp & 0x3f));
		}
	}

	std::string string()
	{
		std::string out;
		p_++; // "
		while (p_ < e_) {
			unsigned char c = (unsigned char)*p_++;
			if (c == '"')
				return out;
			if (c != '\\') {
				out += (char)c;
				continue;
			}
			if (p_ >= e_) {
				fail();
				return out;
			}
			c = (unsigned char)*p_++;
			switch (c) {
			case '"': out += '"'; break;
			case '\\': out += '\\'; break;
			case '/': out += '/'; break;
			case 'b': out += '\b'; break;
			case 'f': out += '\f'; break;
			case 'n': out += '\n'; break;
			case 'r': out += '\r'; break;
			case 't': out += '\t'; break;
			case 'u': {
				if (e_ - p_ < 4) {
					fail();
					return out;
				}
				unsigned cp = 0;
				for (int i = 0; i < 4; i++) {
					int v = hex((unsigned char)*p_++);
					if (v < 0) {
						fail();
						return out;
					}
					cp = (cp << 4) | (unsigned)v;
				}
				utf8(out, cp);
				break;
			}
			default:
				fail();
				return out;
			}
		}
		fail();
		return out;
	}
};

bool read_file(const std::string& path, std::string& out)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return false;
	in.seekg(0, std::ios::end);
	std::streamoff size = in.tellg();
	if (size < 0 || (unsigned long long)size > kMaxFile)
		return false;
	in.seekg(0, std::ios::beg);
	out.resize((size_t)size);
	if (size && !in.read(&out[0], size))
		return false;
	return true;
}

bool parse_file(const std::string& path, Json& out)
{
	std::string text;
	if (!read_file(path, text))
		return false;
	Parser parser(text.data(), text.size());
	out = parser.parse();
	return parser.ok();
}

void read_string_set(const Json* j, std::set<std::string>& out)
{
	if (!j || j->type != Json::ARR)
		return;
	for (const Json& v : j->a)
		if (v.type == Json::STR)
			out.insert(v.s);
}

void read_string_list(const Json* j, std::vector<std::string>& out)
{
	if (!j || j->type != Json::ARR)
		return;
	for (const Json& v : j->a)
		if (v.type == Json::STR)
			out.push_back(v.s);
}

bool as_bool(const Json* j, bool fallback)
{
	return j && j->type == Json::BOOL ? j->b : fallback;
}

std::string dirname_of(const std::string& path)
{
	size_t slash = path.find_last_of('/');
	return slash == std::string::npos ? std::string(".") : path.substr(0, slash);
}

std::string join_path(const std::string& dir, const std::string& name)
{
	return dir == "." ? name : dir + "/" + name;
}

bool file_exists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

std::string find_hma_config()
{
	const char* patterns[] = {
		"/data/misc/hide_my_applist*/config.json",
		"/data/system/hide_my_applist*/config.json",
	};
	std::string best;
	time_t best_time = 0;

	for (const char* pattern : patterns) {
		glob_t g;
		if (glob(pattern, 0, nullptr, &g) != 0)
			continue;
		for (size_t i = 0; i < g.gl_pathc; i++) {
			struct stat st;
			if (stat(g.gl_pathv[i], &st) != 0 || !S_ISREG(st.st_mode))
				continue;
			if (best.empty() || st.st_mtime > best_time) {
				best = g.gl_pathv[i];
				best_time = st.st_mtime;
			}
		}
		globfree(&g);
	}
	return best;
}

struct Package {
	unsigned app_id = 0;
	bool system = false;
};

using Packages = std::map<std::string, Package>;

bool load_packages(const std::string& path, Packages& packages)
{
	std::ifstream in(path);
	if (!in)
		return false;
	std::string line;
	while (std::getline(in, line)) {
		std::istringstream row(line);
		std::string name;
		std::string id;
		if (!(row >> name >> id))
			continue;
		char* end = nullptr;
		unsigned long value = strtoul(id.c_str(), &end, 10);
		if (!end || *end)
			continue;
		Package pkg;
		pkg.app_id = (unsigned)(value % 100000);
		std::string last;
		while (row >> last) {
		}
		pkg.system = last == "@system" || last == "@product";
		packages.emplace(name, pkg);
	}
	return !packages.empty();
}

struct CallerRule {
	bool whitelist = false;
	bool exclude_system = true;
	std::set<std::string> extra;
	std::set<std::string> opposite;
	std::vector<std::string> templates;
	std::vector<std::string> presets;
};

struct Config {
	std::map<std::string, CallerRule> scope;
	std::map<std::string, std::set<std::string>> templates;
	std::set<std::string> ignored_for_presets;
};

struct Presets {
	std::map<std::string, std::set<std::string>> members;
	std::set<std::string> cached_names;
	std::set<std::string> gms_connected;
	bool cache_found = false;
};

bool load_config(const std::string& path, Config& config)
{
	Json root;
	if (!parse_file(path, root) || root.type != Json::OBJ)
		return false;

	if (const Json* scope = root.get("scope"); scope && scope->type == Json::OBJ) {
		for (const auto& [caller, value] : scope->o) {
			if (value.type != Json::OBJ)
				continue;
			CallerRule rule;
			rule.whitelist = as_bool(value.get("useWhitelist"), false);
			rule.exclude_system = as_bool(value.get("excludeSystemApps"), true);
			read_string_set(value.get("extraAppList"), rule.extra);
			read_string_set(value.get("extraOppositeAppList"), rule.opposite);
			read_string_list(value.get("applyTemplates"), rule.templates);
			read_string_list(value.get("applyPresets"), rule.presets);
			config.scope.emplace(caller, std::move(rule));
		}
	}
	if (const Json* templates = root.get("templates"); templates && templates->type == Json::OBJ) {
		for (const auto& [name, value] : templates->o) {
			std::set<std::string> apps;
			if (value.type == Json::OBJ)
				read_string_set(value.get("appList"), apps);
			config.templates.emplace(name, std::move(apps));
		}
	}
	read_string_set(root.get("ignoredPackagesForPresets"), config.ignored_for_presets);
	return true;
}

void load_presets(const std::string& path, Presets& presets)
{
	Json root;
	if (!parse_file(path, root) || root.type != Json::OBJ)
		return;
	presets.cache_found = true;
	if (const Json* cache = root.get("cache"); cache && cache->type == Json::OBJ) {
		for (const auto& [name, value] : cache->o) {
			std::set<std::string> apps;
			read_string_set(&value, apps);
			presets.members[name].insert(apps.begin(), apps.end());
			presets.cached_names.insert(name);
		}
	}
	read_string_set(root.get("riskyPackageCache"), presets.gms_connected);
}

bool critical_package(const std::string& name)
{
	static const std::set<std::string> critical = {
		"android",
		"com.android.systemui",
		"com.android.settings",
		"com.android.phone",
		"com.android.server.telecom",
		"com.google.android.gms",
		"com.google.android.gsf",
		"com.android.vending",
		"org.frknkrc44.hma_oss",
		"me.weishu.kernelsu",
		"com.topjohnwu.magisk",
		"com.anydesk.anydeskandroid",
	};
	return critical.count(name) != 0;
}

bool in_template(const Config& config, const CallerRule& rule,
		 const std::string& target)
{
	for (const std::string& name : rule.templates) {
		auto it = config.templates.find(name);
		if (it != config.templates.end() && it->second.count(target))
			return true;
	}
	return false;
}

bool in_preset(const Presets& presets, const CallerRule& rule,
	       const std::string& target, std::set<std::string>& missing)
{
	for (const std::string& name : rule.presets) {
		auto it = presets.members.find(name);
		if (it != presets.members.end() && it->second.count(target))
			return true;
		if (!presets.cached_names.count(name))
			missing.insert(name);
	}
	return false;
}

bool gms_ignored(const Presets& presets, const std::string& caller,
		 const std::string& target, bool preset_rule)
{
	std::string probe = caller;
	if (preset_rule && probe == kVending)
		probe = kGms;
	if (probe != kGms && probe != kGsf)
		return false;
	return presets.gms_connected.count(target) || target == kAnydesk;
}

bool hides(const Config& config, const Presets& presets,
	   const std::string& caller, const CallerRule& rule,
	   const std::string& target, const Package& target_pkg,
	   std::set<std::string>& missing_presets)
{
	if (caller == target)
		return false;
	if (critical_package(caller) || critical_package(target))
		return false;

	if (rule.extra.count(target))
		return !rule.whitelist;
	if (rule.opposite.count(target))
		return rule.whitelist;

	if (in_template(config, rule, target))
		return !rule.whitelist && !gms_ignored(presets, caller, target, false);

	if (!config.ignored_for_presets.count(target) &&
	    in_preset(presets, rule, target, missing_presets))
		return !gms_ignored(presets, caller, target, true);

	if (rule.whitelist) {
		if (rule.exclude_system && target_pkg.system)
			return false;
		return true;
	}
	return false;
}

std::string json_escape(const std::string& text)
{
	std::string out;
	for (char c : text) {
		switch (c) {
		case '\\': out += "\\\\"; break;
		case '"': out += "\\\""; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default: out += c;
		}
	}
	return out;
}

std::string report_json(const std::string& config_path,
			const std::string& preset_path,
			const std::string& packages_path, size_t callers,
			size_t rules, bool truncated,
			const std::vector<std::string>& warnings)
{
	std::string out = "{\"ok\":true,\"config\":\"";
	out += json_escape(config_path);
	out += "\",\"presetCache\":\"";
	out += json_escape(preset_path);
	out += "\",\"packages\":\"";
	out += json_escape(packages_path);
	out += "\",\"callers\":" + std::to_string(callers);
	out += ",\"rules\":" + std::to_string(rules);
	out += ",\"truncated\":";
	out += truncated ? "true" : "false";
	out += ",\"warnings\":[";
	for (size_t i = 0; i < warnings.size(); i++) {
		if (i) out += ',';
		out += '"' + json_escape(warnings[i]) + '"';
	}
	out += "]}";
	return out;
}

bool write_file(const std::string& path, const std::string& text)
{
	std::string dir = dirname_of(path);
	if (!dir.empty() && dir != ".")
		mkdir(dir.c_str(), 0700);
	std::string tmp = path + ".tmp." + std::to_string((long)getpid());
	std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
	if (!out)
		return false;
	out.write(text.data(), (std::streamsize)text.size());
	out.close();
	if (!out)
		return false;
	chmod(tmp.c_str(), 0600);
	if (rename(tmp.c_str(), path.c_str()) != 0) {
		unlink(tmp.c_str());
		return false;
	}
	return true;
}

void usage()
{
	fprintf(stderr,
		"usage: fgp-hma [--config PATH] [--preset-cache PATH]\n"
		"               [--packages PATH] [--out PATH] [--report PATH]\n"
		"               [--status]\n");
}

} // namespace

int main(int argc, char** argv)
{
	std::string config_path;
	std::string preset_path;
	std::string packages_path = "/data/system/packages.list";
	std::string out_path = "/data/adb/fgetpriority/hma.rules";
	std::string report_path;
	bool status = false;

	for (int i = 1; i < argc; i++) {
		std::string arg = argv[i];
		auto value = [&](std::string& dst) {
			if (i + 1 >= argc) {
				usage();
				exit(2);
			}
			dst = argv[++i];
		};
		if (arg == "--config") value(config_path);
		else if (arg == "--preset-cache") value(preset_path);
		else if (arg == "--packages") value(packages_path);
		else if (arg == "--out") value(out_path);
		else if (arg == "--report") value(report_path);
		else if (arg == "--status") status = true;
		else if (arg == "--help" || arg == "-h") {
			usage();
			return 0;
		} else {
			usage();
			return 2;
		}
	}

	if (config_path.empty())
		config_path = find_hma_config();
	if (preset_path.empty() && !config_path.empty()) {
		std::string dir = dirname_of(config_path);
		std::string v2 = join_path(dir, "preset_cache_v2.json");
		std::string v1 = join_path(dir, "preset_cache.json");
		preset_path = file_exists(v2) ? v2 : (file_exists(v1) ? v1 : v2);
	}

	if (status) {
		printf("{\"ok\":true,\"config\":\"%s\",\"configFound\":%s,"
		       "\"presetCache\":\"%s\",\"presetCacheFound\":%s,"
		       "\"packages\":\"%s\",\"packagesFound\":%s}\n",
		       json_escape(config_path).c_str(),
		       file_exists(config_path) ? "true" : "false",
		       json_escape(preset_path).c_str(),
		       file_exists(preset_path) ? "true" : "false",
		       json_escape(packages_path).c_str(),
		       file_exists(packages_path) ? "true" : "false");
		return 0;
	}

	if (config_path.empty() || !file_exists(config_path)) {
		fprintf(stderr, "HMA-OSS config.json was not found\n");
		return 2;
	}
	if (!file_exists(packages_path)) {
		fprintf(stderr, "package list not found: %s\n", packages_path.c_str());
		return 3;
	}

	Config config;
	if (!load_config(config_path, config)) {
		fprintf(stderr, "cannot read HMA-OSS config: %s\n", config_path.c_str());
		return 4;
	}
	Packages packages;
	if (!load_packages(packages_path, packages)) {
		fprintf(stderr, "cannot read package list: %s\n", packages_path.c_str());
		return 3;
	}
	Presets presets;
	if (file_exists(preset_path))
		load_presets(preset_path, presets);

	std::vector<std::pair<unsigned, unsigned>> pairs;
	std::set<std::string> missing_presets;
	std::vector<std::string> warnings;
	size_t callers = 0;

	for (const auto& [caller, rule] : config.scope) {
		auto caller_pkg = packages.find(caller);
		if (caller_pkg == packages.end())
			continue;
		unsigned caller_id = caller_pkg->second.app_id;
		if (caller_id < kAppMin || caller_id > kAppMax)
			continue;
		if (critical_package(caller))
			continue;

		std::set<unsigned> targets;
		for (const auto& [target, pkg] : packages) {
			if (target == caller)
				continue;
			if (pkg.app_id < kAppMin || pkg.app_id > kAppMax)
				continue;
			if (pkg.app_id == caller_id)
				continue;
			if (hides(config, presets, caller, rule, target, pkg,
				  missing_presets))
				targets.insert(pkg.app_id);
		}
		if (targets.empty())
			continue;
		callers++;
		for (unsigned target : targets)
			pairs.emplace_back(caller_id, target);
	}

	std::sort(pairs.begin(), pairs.end());
	pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
	bool truncated = pairs.size() > kMaxPairs;
	if (truncated)
		pairs.resize(kMaxPairs);

	std::string text;
	for (const auto& [caller, target] : pairs) {
		text += std::to_string(caller);
		text += ' ';
		text += std::to_string(target);
		text += '\n';
	}
	if (!write_file(out_path, text)) {
		fprintf(stderr, "cannot write %s\n", out_path.c_str());
		return 5;
	}

	if (!presets.cache_found)
		warnings.emplace_back("preset_cache_missing");
	for (const std::string& name : missing_presets)
		warnings.emplace_back("preset_not_in_cache:" + name);
	if (truncated)
		warnings.emplace_back("rules_truncated_at_4096");

	std::string report = report_json(config_path, preset_path, packages_path,
					 callers, pairs.size(), truncated, warnings);
	printf("%s\n", report.c_str());
	if (!report_path.empty())
		write_file(report_path, report + "\n");
	return 0;
}