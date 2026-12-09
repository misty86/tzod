// SaveFile.cpp

#include "stdafx.h"
#include "SaveFile.h"

#include "gc/Object.h"

SaveFile::SaveFile(const SafePtr<FS::Stream> &s, bool loading)
  : _stream(s)
  , _load(loading)
{
	// id 0 means NULL; without this entry every reference to the first saved object was lost
	_indexToPtr.push_back(NULL);
}

void SaveFile::RegPointer(GC_Object *ptr)
{
	assert(!_ptrToIndex.count(ptr));
	_ptrToIndex[ptr] = _indexToPtr.size();
	_indexToPtr.push_back(ptr);
}

size_t SaveFile::GetPointerId(GC_Object *ptr) const
{
	if( ptr->IsEffect() )
		return 0; // not saved; the owner makes it again in RestoreEffects
	PtrToIndex::const_iterator it = _ptrToIndex.find(ptr);
	assert(_ptrToIndex.end() != it);
	return _ptrToIndex.end() != it ? it->second : 0; // an object that is not saved becomes NULL
}

GC_Object* SaveFile::RestorePointer(size_t id) const
{
	if( _indexToPtr.size() <= id )
		throw std::runtime_error("(Unserialize) invalid pointer id");
	return _indexToPtr[id];
}

void SaveFile::Serialize(string_t &str)
{
	string_t::size_type len = str.length();
	Serialize(len);
	if( len )
	{
		if( loading() )
		{
			std::vector<string_t::value_type> buffer(len);
			SerializeArray(&*buffer.begin(), len);
			str.resize(0);
			str.reserve(len);
			str.insert(str.begin(), buffer.begin(), buffer.end());
		}
		else
		{
			SerializeArray(const_cast<string_t::value_type*>(str.data()), len);
		}
	}
}


// end of file
