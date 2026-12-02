// Balance.cpp

#include "stdafx.h"
#include "Balance.h"
#include "core/debug.h"

namespace bal
{
#define BALANCE_DEFINE(name, def, desc) float name = def;
	BALANCE_VARS(BALANCE_DEFINE)
#undef BALANCE_DEFINE
}

static const BalanceVar s_vars[] =
{
#define BALANCE_ENTRY(name, def, desc) { #name, &bal::name, def, desc },
	BALANCE_VARS(BALANCE_ENTRY)
#undef BALANCE_ENTRY
};

const BalanceVar* GetBalanceVars(size_t *count)
{
	*count = sizeof(s_vars) / sizeof(s_vars[0]);
	return s_vars;
}

const BalanceVar* FindBalanceVar(const std::string &name)
{
	for( size_t i = 0; i < sizeof(s_vars) / sizeof(s_vars[0]); ++i )
	{
		if( name == s_vars[i].name )
			return &s_vars[i];
	}
	return NULL;
}

bool SetBalance(const std::string &name, float value)
{
	const BalanceVar *var = FindBalanceVar(name);
	if( !var )
		return false;
	*var->value = value;
	UpdateLuaBalance();
	return true;
}

void ResetBalance()
{
	for( size_t i = 0; i < sizeof(s_vars) / sizeof(s_vars[0]); ++i )
		*s_vars[i].value = s_vars[i].def;
	UpdateLuaBalance();
}

void LoadBalance(const char *fileName)
{
	ResetBalance();
	FILE *f = fopen(fileName, "r");
	if( !f )
	{
		SaveBalance(fileName); // no file: the original numbers, written out so there is a file to edit
		return;
	}
	char line[256];
	while( fgets(line, sizeof(line), f) )
	{
		char name[64];
		float value;
		if( 2 != sscanf(line, " %63[a-z_0-9] = %f", name, &value) )
			continue; // comments and empty lines
		if( const BalanceVar *var = FindBalanceVar(name) )
			*var->value = value;
		else
			TRACE("balance: unknown parameter '%s' in %s", name, fileName);
	}
	fclose(f);
	UpdateLuaBalance();
}

bool SaveBalance(const char *fileName)
{
	FILE *f = fopen(fileName, "w");
	if( !f )
		return false;
	fputs("-- gameplay balance (F9 in the game); delete this file to restore the original numbers\n", f);
	for( size_t i = 0; i < sizeof(s_vars) / sizeof(s_vars[0]); ++i )
	{
		// the shortest text that loads back as the same float: 0.65, not 0.649999976
		char value[32];
		sprintf_s(value, "%g", *s_vars[i].value);
		if( strtof(value, NULL) != *s_vars[i].value ) // strtof rounds like the sscanf in LoadBalance
			sprintf_s(value, "%.9g", *s_vars[i].value);
		fprintf(f, "%s = %s; -- %s\n", s_vars[i].name, value, s_vars[i].desc);
	}
	fclose(f);
	return true;
}

void UpdateLuaBalance()
{
	lua_State *L = g_env.L;
	if( !L )
		return; // called again after the scripting system starts
	lua_newtable(L);
	for( size_t i = 0; i < sizeof(s_vars) / sizeof(s_vars[0]); ++i )
	{
		lua_pushnumber(L, *s_vars[i].value);
		lua_setfield(L, -2, s_vars[i].name);
	}
	lua_setglobal(L, "balance");
}

// end of file
