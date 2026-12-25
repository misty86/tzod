// crate.h

#include "RigidBodyDinamic.h"


class GC_Crate : public GC_RigidBodyDynamic
{
	DECLARE_SELF_REGISTRATION(GC_Crate);
	void MarkDrivingNodes(int delta);
	void Serialize(SaveFile &f) override;

public:
	GC_Crate(float x, float y);
	GC_Crate(FromFile);
	~GC_Crate();
	void MoveTo(const vec2d &pos) override;
	void Kill() override;

	virtual void OnDestroy();

	virtual float GetDefaultHealth() const { return 50; }
	virtual unsigned char GetPassability() const { return 0; }
};


// end of file
