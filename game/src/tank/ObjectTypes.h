// ObjectTypes.h
//
// Every type of game object that a map can hold: its name in map files and scripts, its
// description and its size and layer in the editor. The types register themselves (ED_ACTOR in
// the class registration of gc/*).

#pragma once

class GC_Object;

class ObjectTypes
{
private:
	typedef GC_Object* (*CreateProc) (float, float);
	
	template<class T>
	static GC_Object* CreateActor(float x, float y)
	{
		return new T(x, y);
	}

	template<class T>
	static GC_Object* CreateService(float x, float y)
	{
		return new T();
	}

	struct EdItem
	{
		CreateProc    Create;
		int           layer;
		float         align;
		float         offset;
		vec2d         size;
		bool          service;
		const char*   name;
		const char*   desc;
	};

	typedef std::map<ObjectType, EdItem> type2item;
	typedef std::map<string_t, ObjectType> name2type;
	typedef std::vector<ObjectType> index2type;

	static type2item& get_t2i()
	{
		static type2item t2i;
		return t2i;
	}
	static name2type& get_n2t()
	{
		static name2type n2t;
		return n2t;
	}
	static index2type& get_i2t()
	{
		static index2type i2t; // sort by desc
		return i2t;
	}

	static bool CompareTypes(ObjectType left, ObjectType right)
	{
		return 0 <= strcmp(get_t2i()[left].desc, get_t2i()[right].desc);
	}
	static void SortTypesByDesc()
	{
		std::sort(get_i2t().begin(), get_i2t().end(), &CompareTypes);
	}

public:
	static int GetTypeCount()
	{
		return get_i2t().size();
	}
	static const EdItem& GetTypeInfoByIndex(int typeIndex)
	{
		return get_t2i()[get_i2t()[typeIndex]];
	}
	static const EdItem& GetTypeInfo(ObjectType type)
	{
		return get_t2i()[type];
	}
	static ObjectType GetTypeByIndex(int typeIndex)
	{
		return get_i2t()[typeIndex];
	}
	static ObjectType GetTypeByName(const char *name)
	{
		name2type::const_iterator it = get_n2t().find(name);
		return get_n2t().end() != it ? it->second : INVALID_OBJECT_TYPE;
	}
	static const char* GetTypeName(ObjectType type)
	{
		assert(IsRegistered(type));
		return get_t2i()[type].name;
	}
	template<class T>
	static void RegisterActor( const char *name, const char *desc, int layer, float width,
	                           float height, float align, float offset )
	{
		assert( !IsRegistered(T::GetTypeStatic()) );
		assert( 0 == get_n2t().count(name) );
		EdItem ei;
		ei.desc    = desc;  // index in localization table
		ei.name    = name;
		ei.layer   = layer;
		ei.size    = vec2d(width, height);
		ei.align   = align;
		ei.offset  = offset;
		ei.service = false;
		ei.Create  = CreateActor<T>;
		get_t2i()[T::GetTypeStatic()] = ei;
		get_n2t()[name] = T::GetTypeStatic();
		get_i2t().push_back(T::GetTypeStatic());
	//	SortTypesByDesc();
	}
	template<class T>
	static void RegisterService( const char *name, const char *desc )
	{
		assert( !IsRegistered(T::GetTypeStatic()) );
		assert( 0 == get_n2t().count(name) );
		EdItem ei = {0};
		ei.desc    = desc;
		ei.name    = name;
		ei.service = true;
		ei.Create  = CreateService<T>;
		get_t2i()[T::GetTypeStatic()] = ei;
		get_n2t()[name] = T::GetTypeStatic();
		get_i2t().push_back(T::GetTypeStatic());
	//	SortTypesByDesc();
	}
	static bool IsRegistered(ObjectType type)
	{
		return (get_t2i().find(type) != get_t2i().end());
	}
};

#define ED_SERVICE(name, desc) ObjectTypes::RegisterService<__ThisClass>((name), (desc))

#define ED_ACTOR(name, desc, layer, width, height, align, offset)   \
	ObjectTypes::RegisterActor<__ThisClass>(                              \
	(name), (desc), (layer), (width), (height), (align), (offset) )

#define ED_ITEM(name, desc, layer) ED_ACTOR(name, desc, layer, 2, 2, CELL_SIZE/2, 0)
#define ED_LAND(name, desc, layer) ED_ACTOR(name, desc, layer, CELL_SIZE, CELL_SIZE, CELL_SIZE, CELL_SIZE/2)
#define ED_TURRET(name, desc) ED_ACTOR(name, desc, 0, CELL_SIZE*2, CELL_SIZE*2, CELL_SIZE, CELL_SIZE)

///////////////////////////////////////////////////////////////////////////////

// end of file
