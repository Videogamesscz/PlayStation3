#include <System/ParamInst.hpp>
#include <JSystem/JGeometry.hpp>
#include <JSystem/JDrama/JDRFlag.hpp>

template <typename T> void TParamT<T>::load(JSUMemoryInputStream& stream)
{
	// TODO: fakematch
	u8 discard[16];

	stream.read(&discard[8], 4);
	stream.read(&value, sizeof(T));
#if defined(TARGET_PC) && !PORT_HOST_BE
	{
		u8* v = (u8*)&value;
		u32 w = sizeof(T) == 12 ? 4 : sizeof(T);
		for (u32 o = 0; o + w <= sizeof(T); o += w)
			for (u32 i = 0; i < w / 2; i++) {
				u8 t            = v[o + i];
				v[o + i]         = v[o + w - 1 - i];
				v[o + w - 1 - i] = t;
			}
	}
#endif
};

template class TParamT<u8>;
template class TParamT<s16>;
template class TParamT<u16>;
template class TParamT<s32>;
template class TParamT<f32>;
template class TParamT<JDrama::TFlagT<u16> >;
template class TParamT<JDrama::TFlagT<u32> >;
template class TParamT<JGeometry::TVec3<f32> >;
