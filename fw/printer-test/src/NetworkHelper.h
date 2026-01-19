#ifndef NetworkHelper_H
#define NetworkHelper_H

#include <Arduino.h>

class NetworkHelper {
	public:
		NetworkHelper(const char* ssid, const char* password);
		void begin();
		void scanNetworks();
		void connectNetwork();
	private:
		const char* _ssid;
		const char* _password;
};

#endif
