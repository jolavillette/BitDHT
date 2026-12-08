/*******************************************************************************
 * util/bdfile.cc                                                              *
 *                                                                             *
 * BitDHT: An Flexible DHT library.                                            *
 *                                                                             *
 * Copyright 2011 by Robert Fernie <bitdht@lunamutt.com>                       *
 *                                                                             *
 * This program is free software: you can redistribute it and/or modify        *
 * it under the terms of the GNU Affero General Public License as              *
 * published by the Free Software Foundation, either version 3 of the          *
 * License, or (at your option) any later version.                             *
 *                                                                             *
 * This program is distributed in the hope that it will be useful,             *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of              *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                *
 * GNU Affero General Public License for more details.                         *
 *                                                                             *
 * You should have received a copy of the GNU Affero General Public License    *
 * along with this program. If not, see <https://www.gnu.org/licenses/>.       *
 *                                                                             *
 *******************************************************************************/
#ifdef WIN32
#include <windows.h>
#else
#include <fcntl.h>
#endif

#include <stdio.h>
#include <errno.h>
#include <unistd.h>
#include "bdfile.h"

#ifdef WIN32
static bool ConvertUtf8ToUtf16(const std::string& source, std::wstring& dest) {
	if (source.empty()) {
		dest.clear();
		return true;
	}

	int nbChars = MultiByteToWideChar(CP_UTF8, 0, source.c_str(), -1, 0, 0);
	if(nbChars == 0) {
		return false;
	}

	wchar_t* utf16Name = new wchar_t[nbChars];
	if( MultiByteToWideChar(CP_UTF8, 0, source.c_str(), -1, utf16Name, nbChars) == 0) {
		delete[] utf16Name;
		return false;
	}

	dest = utf16Name;
	delete[] utf16Name;

	return true;
}
#endif

/* Writes the data of a closed file to the disk. Without it the rename that
 * follows can reach the disk before the data, and a power cut or a crash of
 * the machine leaves the renamed file empty or full of zeros. */
static void syncToDisk(const std::string& file)
{
#ifdef WIN32
	std::wstring f;
	librs::util::ConvertUtf8ToUtf16(file, f);

	HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE,
	                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
	                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return;

	FlushFileBuffers(h);
	CloseHandle(h);
#else
	int fd = open(file.c_str(), O_RDONLY);
	if (fd < 0)
		return;

#ifdef F_FULLFSYNC
	if (fcntl(fd, F_FULLFSYNC) != 0) /* macOS: fsync() leaves it in the drive's cache */
#endif
		fsync(fd);

	close(fd);
#endif
}

bool bdFile::renameFile(const std::string& from, const std::string& to)
{
	int loops = 0;

	syncToDisk(from);

#ifdef WIN32
	std::wstring f;
	ConvertUtf8ToUtf16(from, f);
	std::wstring t;
	ConvertUtf8ToUtf16(to, t);

	while (!MoveFileEx(f.c_str(), t.c_str(), MOVEFILE_REPLACE_EXISTING))
#else
	std::string f(from),t(to) ;

	while (rename(from.c_str(), to.c_str()) < 0)
#endif
	{
#ifdef WIN32
		if (GetLastError() != ERROR_ACCESS_DENIED)
#else
		if (errno != EACCES)
#endif
			/* set errno? */
			return false ;
#ifdef WIN32
		Sleep(100);				/* ms */
#else
		usleep(100000);				/* us */
#endif

		if (loops >= 30)
			return false ;

		loops++;
	}

	return true ;
}
