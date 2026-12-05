#include "app/SettingsPaths.h"

#include <sys/stat.h>
#include <unistd.h>

#include <FindDirectory.h>

#include <cerrno>
#include <cstdio>

namespace LocalSend {

namespace {

const char* kAppFolder = "LocalSend";


std::string
FindDir(directory_which which)
{
	char buf[B_PATH_NAME_LENGTH];
	if (find_directory(which, -1, true, buf, sizeof(buf)) != B_OK)
		return std::string();
	return buf;
}


bool
Exists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0;
}


// rename, con ripiego su copia + cancellazione tra volumi diversi.
bool
MoveFile(const std::string& from, const std::string& to)
{
	if (rename(from.c_str(), to.c_str()) == 0)
		return true;
	if (errno != EXDEV)
		return false;

	FILE* in = fopen(from.c_str(), "rb");
	if (!in)
		return false;
	FILE* out = fopen(to.c_str(), "wb");
	if (!out) {
		fclose(in);
		return false;
	}
	char buf[16384];
	size_t n;
	bool ok = true;
	while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
		if (fwrite(buf, 1, n, out) != n) {
			ok = false;
			break;
		}
	}
	fclose(in);
	if (fclose(out) != 0)
		ok = false;
	if (!ok) {
		unlink(to.c_str());
		return false;
	}
	unlink(from.c_str());
	return true;
}

} // namespace


std::string
SettingsDir()
{
	std::string base = FindDir(B_USER_SETTINGS_DIRECTORY);
	if (base.empty())
		return ".";
	std::string dir = base + "/" + kAppFolder;
	if (mkdir(dir.c_str(), 0755) != 0 && errno != EEXIST)
		return ".";
	return dir;
}


std::string
SettingsPath(const std::string& name)
{
	return SettingsDir() + "/" + name;
}


bool
MigrateLegacyFile(const std::string& legacyName, const std::string& name)
{
	std::string target = SettingsPath(name);
	if (Exists(target))
		return false;

	std::string candidates[2];
	char cwd[B_PATH_NAME_LENGTH];
	if (getcwd(cwd, sizeof(cwd)) != NULL)
		candidates[0] = std::string(cwd) + "/" + legacyName;
	std::string home = FindDir(B_USER_DIRECTORY);
	if (!home.empty())
		candidates[1] = home + "/" + legacyName;

	for (const std::string& from : candidates) {
		if (!from.empty() && Exists(from) && MoveFile(from, target))
			return true;
	}
	return false;
}

} // namespace LocalSend
