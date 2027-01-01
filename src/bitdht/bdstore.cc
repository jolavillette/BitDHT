/*******************************************************************************
 * bitdht/bdstore.cc                                                           *
 *                                                                             *
 * BitDHT: An Flexible DHT library.                                            *
 *                                                                             *
 * Copyright 2011 by Robert Fernie <bitdht@lunamutt.com>                       *
 * Copyright 2025      David Bears <dbear4q@gmail.com>                         *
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

#include "bitdht/bdstore.h"
#include "util/bdnet.h"
#include "util/bdfile.h"

#include <stdio.h>
#include <iostream>

#ifdef BD_EMBED_BDBOOT
#include "bitdht/bdboot_embed.hh"
#endif

//#define DEBUG_STORE 1

bdStore::bdStore(std::string file, std::string backupfile, bdDhtFunctions *fns)
	:mFns(fns)
{
#ifdef DEBUG_STORE
	std::cerr << "bdStore::bdStore(" << file << ")";
	std::cerr << std::endl;
#endif

	/* read data from file */
	mStoreFile = file;
	mStoreFileBak = backupfile;
	mStartFailed = false;

	reloadFromStore();
}

int bdStore::clear()
{
	mIndex = 0;
	store.clear();
	return 1;
}

void bdStore::setStartFailed(bool failed)
{
	mStartFailed = failed;
}

int bdStore::reloadFromStore()
{
	if (mStartFailed && (mStoreFileBak != ""))
	{
		/* the peers of the store may all be gone: one of each file in turn */
		std::list<bdPeer> others;
		reloadFromStore(mStoreFileBak);
		others.swap(store);
		reloadFromStore(mStoreFile);

		std::list<bdPeer>::iterator it = store.begin();
		while(!others.empty())
		{
			if (it != store.end())
			{
				++it;
			}
			store.splice(it, others, others.begin());
		}
		return !store.empty();
	}

	int result = reloadFromStore(mStoreFile);
	if( result != 0 && store.size() > 0){
		return result;
	} else if(mStoreFileBak != "") { //Nothing loaded, try the backup file
		return reloadFromStore(mStoreFileBak);
	} else {
		#ifdef BD_EMBED_BDBOOT
		return reloadFromEmbed();
		#else
		return 0;
		#endif
	}
}

int bdStore::reloadFromStore(std::string file)
{
	clear();

	FILE *fd = fopen(file.c_str(), "r");
	if (!fd)
	{
		fprintf(stderr, "Failed to Open File: %s ... No Peers\n", file.c_str());
		return 0;
	}


	char line[10240];
	char addr_str[10240];
	struct sockaddr_in addr;
	addr.sin_family = PF_INET;
	unsigned short port;

	while(line == fgets(line, 10240, fd))
	{
		if (2 == sscanf(line, "%s %hd", addr_str, &port))
		{
			if (bdnet_inet_aton(addr_str, &(addr.sin_addr)))
			{
				addr.sin_port = htons(port);
				bdPeer peer;
				bdZeroNodeId(&(peer.mPeerId.id));
				peer.mPeerId.addr = addr;
				peer.mLastSendTime = 0;
				peer.mLastRecvTime = 0;
				store.push_back(peer);
#ifdef DEBUG_STORE
				fprintf(stderr, "Read: %s %d\n", inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
#endif
			}
		}
	}

	fclose(fd);

#ifdef DEBUG_STORE
	fprintf(stderr, "Read %ld Peers\n", (long) store.size());
#endif

	return 1;

}

int
bdStore::reloadFromEmbed() {
#ifdef BD_EMBED_BDBOOT
	clear();
	size_t i;
	for(i = 0; i < bdboot_embed_count; ++i) {
		bdPeer peer;
		bdZeroNodeId(&(peer.mPeerId.id));
		peer.mPeerId.addr = bdboot_embed[i];
		peer.mLastSendTime = 0;
		peer.mLastRecvTime = 0;
		store.push_back(peer);
	}
	return (int)i;
#else
	return 0;
#endif
}

// This is a very ugly function!
int 	bdStore::getPeer(bdPeer *peer)
{
#ifdef DEBUG_STORE
	fprintf(stderr, "bdStore::getPeer() %ld Peers left\n", (long) store.size());
#endif

	std::list<bdPeer>::iterator it;
	int i = 0;
	for(it = store.begin(); (it != store.end()) && (i < mIndex); it++, i++) ; /* empty loop */
	if (it != store.end())
	{
		*peer = *it;
		mIndex++;
		return 1;
	}
	return 0;
}

int     bdStore::filterIpList(const std::list<struct sockaddr_in> &filteredIPs)
{
	// Nasty O(n^2) iteration over 500 entries!!!.
	// hope its not used to often.

	// Returns the number of entries erased. Nothing is printed here: the
	// caller reports the total (one line per entry flooded the log).

	int erased = 0;
	std::list<struct sockaddr_in>::const_iterator it;
	for(it = filteredIPs.begin(); it != filteredIPs.end(); it++)
	{
		std::list<bdPeer>::iterator sit;
		for(sit = store.begin(); sit != store.end();)
		{
			if (it->sin_addr.s_addr == sit->mPeerId.addr.sin_addr.s_addr)
			{
#ifdef DEBUG_STORE
				std::cerr << "bdStore::filterIpList() Found Bad entry in Store. Erasing!";
				std::cerr << std::endl;
#endif
				sit = store.erase(sit);
				erased++;
			}
			else
			{
				sit++;
			}
		}
	}
	return erased;
}



#define MAX_ENTRIES 500

	/* maintain a sorted list */
void	bdStore::addStore(bdPeer *peer)
{
#ifdef DEBUG_STORE
	std::cerr << "bdStore::addStore() ";
	mFns->bdPrintId(std::cerr, &(peer->mPeerId));
	std::cerr << std::endl;
#endif

	/* remove old entry */

	std::list<bdPeer>::iterator it;
	for(it = store.begin(); it != store.end(); )
	{
		if ((it->mPeerId.addr.sin_addr.s_addr == peer->mPeerId.addr.sin_addr.s_addr) &&
		    (it->mPeerId.addr.sin_port == peer->mPeerId.addr.sin_port))
		{
#ifdef DEBUG_STORE
			std::cerr << "bdStore::addStore() Removed Existing Entry: ";
			mFns->bdPrintId(std::cerr, &(it->mPeerId));
			std::cerr << std::endl;
#endif
			it = store.erase(it);
		}
		else
		{
			it++;
		}
	}

#ifdef DEBUG_STORE
	std::cerr << "bdStore::addStore() Push_back";
	std::cerr << std::endl;
#endif
	store.push_back(*peer);

	while(store.size() > MAX_ENTRIES)
	{
#ifdef DEBUG_STORE
		std::cerr << "bdStore::addStore() pop_front()";
		std::cerr << std::endl;
#endif
		store.pop_front();
	}
}

void	bdStore::writeStore(std::string file)
{
	/* write out store */
#ifdef DEBUG_STORE
	fprintf(stderr, "bdStore::writeStore(%s) =  %d entries\n", file.c_str(), store.size());
#endif

	if (store.size() < MAX_ENTRIES / 2)
	{
		/* don't save yet! */
#ifdef DEBUG_STORE
		fprintf(stderr, "bdStore::writeStore() Delaying until more entries\n");
#endif
		return;
	}

	/* Not written here: the whole DHT runs under one mutex, which other
	 * threads wait for, and a write to a busy disk lasts seconds. The DHT
	 * thread takes the content with takeStoreFile() and writes it once the
	 * mutex is released. */

	mPendingFile = file;
	mPendingContent.clear();

	std::list<bdPeer>::iterator it;
	for(it = store.begin(); it != store.end(); it++)
	{
		char line[64];
		snprintf(line, sizeof(line), "%s %d\n", bdnet_inet_ntoa(it->mPeerId.addr.sin_addr).c_str(), ntohs(it->mPeerId.addr.sin_port));
		mPendingContent += line;
#ifdef DEBUG_STORE
		fprintf(stderr, "Storing Peer Address: %s %d\n", inet_ntoa(it->mPeerId.addr.sin_addr), ntohs(it->mPeerId.addr.sin_port));
#endif
	}
}

bool	bdStore::takeStoreFile(std::string& filename, std::string& content)
{
	if (mPendingFile.empty())
		return false;

	filename = mPendingFile;
	content = mPendingContent;

	mPendingFile.clear();
	mPendingContent.clear();
	return true;
}

void	bdStore::writeStore()
{
#if 0
	if (mStoreFile == "")
	{
		return;
	}
#endif
	return writeStore(mStoreFile);
}
