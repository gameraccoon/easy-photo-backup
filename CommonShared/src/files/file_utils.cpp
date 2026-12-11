// Copyright (C) Pavel Grebnev 2026
// Distributed under the MIT License (license terms are at http://opensource.org/licenses/MIT).

#include "common_shared/files/file_utils.h"

namespace Files
{
	bool isFilePathAcceptable(const std::filesystem::path& path) noexcept
	{
		try
		{
			if (path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
			{
				return false;
			}

			std::string segmentStr;
			for (const auto& part : path)
			{
				segmentStr = part.string();
				if (segmentStr.empty() || segmentStr == "." || segmentStr == "..")
				{
					return false;
				}

#ifdef _WIN32
				// ending a folder or file name with a space may confuse Windows, but is allowed on other platforms,
				// and who am I to prohibit people doing weird things if they want to (as long as it doesn't break anything)
				if (segmentStr.back() == ' ')
				{
					return false;
				}
#endif // _WIN32

				for (unsigned char c : segmentStr)
				{
					// check for disallowed ASCII symbols 0 to 19 and 127
					if (c < 0x20 || c == 0x7F)
					{
						return false;
					}
#ifdef _WIN32
					if (c == ':')
					{
						return false;
					}
#endif // _WIN32
				}
			}
		}
		catch (...)
		{
			return false;
		}

		return true;
	}
} // namespace Files
