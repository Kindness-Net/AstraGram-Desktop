/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

class UserData;

namespace Info {
class Controller;
} // namespace Info

namespace Info::Profile {

class SectionStack;

void AddAgentBotSections(
	not_null<SectionStack*> stack,
	not_null<Controller*> controller,
	not_null<UserData*> bot);

} // namespace Info::Profile
