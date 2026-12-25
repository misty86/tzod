// RenderBase.h

#pragma once

///////////////////////////////////////////////////////////////////////////////

struct DisplayMode
{
    UINT Width;
    UINT Height;
    UINT RefreshRate;
    UINT BitsPerPixel;
};

struct MyLine
{
	vec2d       begin;
	vec2d       end;
	SpriteColor color;
};

struct DEV_TEXTURE
{
	union
	{
		unsigned int index;
		void          *ptr;
	};
	bool operator < (const DEV_TEXTURE &r) const
	{
		return ptr < r.ptr;
	}
	bool operator == (const DEV_TEXTURE &r) const
	{
		return ptr == r.ptr;
	}
};

enum RenderMode
{
	RM_LIGHT         = 0,
	RM_WORLD         = 1,
	RM_INTERFACE     = 2,
	RM_NIGHT_TERRAIN = 3,
	RM_MEMORY        = 4,
	RM_MEMORY_UNLIT  = 5,
	RM_WHITE_MASK    = 6,
	//-------------------
	RM_FORCE32BIT    = 0xffffffff
};

enum class ShadowTest { Disabled, Visible, Occluded };

struct MyVertex
{                        // offset  size
	float        x,y,z;  //   0      12
	SpriteColor  color;  //  12       4
	float        u,v;    //  16       8
};

///////////////////////////////////////////////////////////////////////////////

class Image : public RefCounted
{
public:
	virtual const void* GetData() const = 0;
	virtual unsigned long GetBpp() const = 0;
	virtual unsigned long GetWidth() const = 0;
	virtual unsigned long GetHeight() const = 0;
};

///////////////////////////////////////////////////////////////////////////////

interface IRender
{
	// return TRUE if ok
	virtual bool Init(HWND hWnd, const DisplayMode *pMode, bool bFullScreen) = 0;
	virtual void Release() = 0;

	virtual bool getDisplayMode(int index, DisplayMode *pMode) const = 0;
	virtual int  getModeCount() const  = 0;

	virtual void OnResizeWnd() = 0;

	virtual void SetScissor(const RECT *rect) = 0;
	virtual void SetViewport(const RECT *rect) = 0;
	virtual void Camera(const RECT *vp, float x, float y, float scale, float angle) = 0;

    virtual int  GetWidth() const = 0;
    virtual int  GetHeight() const = 0;

    virtual int  GetViewportWidth() const = 0;
    virtual int  GetViewportHeight() const = 0;

	virtual void SetMode (const RenderMode mode) = 0;
	virtual void Begin   (void) = 0;
	virtual void End     (void) = 0;

	virtual void SetAmbient(float ambient) = 0;

	virtual bool TakeScreenshot(TCHAR *fileName) = 0;


	//
	// texture management
	//

	virtual bool TexCreate(DEV_TEXTURE &tex, Image *img) = 0;
	virtual void TexFree(DEV_TEXTURE tex) = 0;


	//
	// high level primitive drawing
	//

	virtual MyVertex* DrawQuad(DEV_TEXTURE tex) = 0;
	virtual MyVertex* DrawFan(size_t nEdges) = 0;

	virtual void DrawLines(const MyLine *lines, size_t count) = 0;

	// Wall shadows for lights (RM_LIGHT). DrawFan calls between ShadowsBegin and ShadowsEnd
	// mark the shadow; the light drawn after ShadowsEnd skips the marked pixels.
	virtual bool HasStencil() const { return false; }
	virtual void ShadowsBegin() {}
	virtual void ShadowsUnmark() {} // DrawFan calls between this and ShadowsEnd are lit after all
	virtual void ShadowsEnd() {}
	virtual void ShadowsOff() {}
	virtual void SetShadowTest(ShadowTest test) {}

	// the application lost or got the focus (Alt+Tab): a fullscreen renderer gives the desktop
	// its own display mode back meanwhile
	virtual void OnActivateApp(bool active) {}

	// softens the light map of the current viewport (RM_LIGHT): sharp shadow edges become gradual
	virtual void BlurLight(float step) {}

};


// end of file
