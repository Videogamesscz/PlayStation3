#include <System/Application.hpp>
#include <sms_modhook.h>

// BSS
TApplication gpApplication;

void main(void)
{
	SMSGetApplication()->initialize();
	({ typedef __typeof__(SMSGetApplication()->proc()) sms_mod_r_; void* sms_mod_t_ = SMS_MOD_SITE(0x80005624); if (sms_mod_t_) ((__typeof__(sms_mod_as_free(static_cast<sms_mod_r_ (TApplication::*)()>(&TApplication::proc))))sms_mod_t_)(SMSGetApplication()); else SMSGetApplication()->proc(); });
	SMSGetApplication()->finalize();
}
