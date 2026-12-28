// Copyright The Phorepoc Authors
// SPDX-License-Identifier: BSD-2-Clause
//
// phewinreg.cpp -- the window registry server (the protocol is phewinreg.h). One CServer2, the window
// records in registration order, one pending change notification per session. Content updates only record the owner's
// FBSERV bitmap handle and damage: the frame process duplicates the bitmap (CFbsBitmap::Duplicate) when it imports it.
// Exits when the last session closes and no window is left, as transient servers do.
#include <e32base.h>
#include <e32debug.h>
#include <hal.h>
#include <fbs.h>
#include <apgcli.h>
#include <akniconutils.h>
#include <AknIconSrvClient.h>
#include "phewinreg.h"

class CRegSession;

class CRegServer : public CServer2
	{
public:
	CRegServer() : CServer2(EPriorityStandard, ESharableSessions) {}
	~CRegServer() { iWins.Close(); iApps.Close(); iIconBmps.ResetAndDestroy(); if (iFbs) RFbsSession::Disconnect(); }
	// the launch API: the launchable apps, built at the first Apps / Open call; the icons are owned here
	RArray<TPheWinApp> iApps;
	RPointerArray<CFbsBitmap> iIconBmps;
	TBool iAppsBuilt = EFalse;
	TBool iFbs = EFalse;
	void BuildAppsL();
	void LoadIconL(TPheWinApp& aApp, RApaLsSession& aLs);
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const;
	void Changed();
	void ContentChanged(TInt aId);
	void SessionOpened() { ++iSessions; }
	void SessionClosed(CRegSession* aSession);
	void SubsChanged(const CRegSession* aOwner);
	void Unsubscribe(CRegSession* aFrame, TInt aSubIndex);
	TInt Find(TInt aId) const
		{
		for (TInt i = 0; i < iWins.Count(); ++i)
			if (iWins[i].iInfo.iId == aId)
				return i;
		return KErrNotFound;
		}
	struct TWin { TPheWinInfo iInfo; const CRegSession* iSession; TUint iStack; TPheWinHints iHints; TUint iPingTick; TInt32 iAppUid; };	// iAppUid: SetAppUid, 0 = none	// iPingTick: NTickCount of the oldest unanswered ping
	TUint iStackTop = 0;			// the last raise / registration: a higher iStack is above its siblings
	void AppendStacked(TDes8& aOut, TInt aParent, TInt aDepth) const
		{
		// the children of aParent (0 = top level; a window whose parent is gone counts as top level), lowest iStack first
		TUint after = 0;
		for (;;)
			{
			TInt best = -1;
			for (TInt i = 0; i < iWins.Count(); ++i)
				{
				const TInt t = iWins[i].iInfo.iTransientFor;
				const TInt parent = (t != 0 && t != iWins[i].iInfo.iId && Find(t) >= 0) ? t : 0;
				if (parent == aParent && iWins[i].iStack > after && (best < 0 || iWins[i].iStack < iWins[best].iStack))
					best = i;
				}
			if (best < 0)
				return;
			after = iWins[best].iStack;
			aOut.Append((const TUint8*)&iWins[best].iInfo, sizeof(TPheWinInfo));
			if (aDepth < 16)		// (a transient-for cycle stops here; its windows are then missing from the list)
				AppendStacked(aOut, iWins[best].iInfo.iId, aDepth + 1);
			}
		}
	RArray<TWin> iWins;
	TInt iNextId = 1;
	TUint iSerial = 1;
	TInt iSessions = 0;
	RPointerArray<CRegSession> iWaiters;
	TUint iContentTicks = 1;		// moves on a content-only update (a GPU window's new frame: same token, no metadata change)
	};

class CRegSession : public CSession2
	{
public:
	~CRegSession() { Server().SessionClosed(this); iSubs.Close(); iActions.Close(); iPointers.Close(); }
	void CreateL() { Server().SessionOpened(); }
	void ServiceL(const RMessage2& aMessage);
	void Complete(TUint aSerial)
		{
		if (!iNotify.IsNull() && aSerial != iSeen)
			iNotify.Complete((TInt)aSerial);
		}
	RMessagePtr2 iNotify;
	TUint iSeen;
	RMessagePtr2 iContentNotify;		// a compositor waiting for the next content-only update
	TUint iContentSeen;
	RMessagePtr2 iWatch;			// an owner waiting for its subscription serial to change
	TInt iWatchSeen;
	RMessagePtr2 iAction;			// an owner waiting for a decoration action on its windows
	RArray<TInt> iActions;			// queued actions ((id << 4) | action), oldest first
	void DeliverAction()
		{
		if (!iAction.IsNull() && iActions.Count())
			{
			iAction.Complete(iActions[0]);
			iActions.Remove(0);
			}
		}
	RMessagePtr2 iPointerMsg;		// an owner waiting for a pointer event on its windows
	RArray<TPheWinPointer> iPointers;	// queued pointer events, oldest first (bounded: KMaxPointers)
	enum { KMaxPointers = 64 };
	void DeliverPointer()
		{
		if (!iPointerMsg.IsNull() && iPointers.Count())
			{
			TPheWinPointerPckg p(iPointers[0]);
			const TInt r = iPointerMsg.Write(0, p);
			iPointerMsg.Complete(r);
			iPointers.Remove(0);
			}
		}
	TInt iSubSerial = 0;			// moves when a subscription to one of this session's windows changes
	struct TSub { TInt iId; TInt iMode; TBool iNews; };		// iNews: a new frame that ContentNext has not named yet
	RArray<TSub> iSubs;				// this session's subscriptions (a frame process)
	RMessagePtr2 iContentNext;		// a compositor waiting for the next window with a new frame
	TInt iLastNamed = 0;			// the window ContentNext named last: the search starts behind it, so that a busy window hides no other
	void DeliverContent()
		{
		const TInt n = iSubs.Count();
		if (iContentNext.IsNull() || !n)
			return;
		TInt first = 0;
		for (TInt s = 0; s < n; ++s)
			if (iSubs[s].iId == iLastNamed)
				first = s + 1;
		for (TInt k = 0; k < n; ++k)
			{
			TSub& s = iSubs[(first + k) % n];
			if (!s.iNews)
				continue;
			s.iNews = EFalse;
			iLastNamed = s.iId;
			iContentNext.Complete(s.iId);
			return;
			}
		}
private:
	CRegServer& Server() const { return *static_cast<CRegServer*>(const_cast<CServer2*>(CSession2::Server())); }
	TBool Subscribed(TInt aId) const
		{
		for (TInt s = 0; s < iSubs.Count(); ++s)
			if (iSubs[s].iId == aId)
				return ETrue;
		return EFalse;
		}
	// a frame's request for window aId (a subscriber only): the window's index, or the error to complete with
	TInt FrameTarget(TInt aId) const
		{
		const TInt i = aId > 0 && aId <= 0x7FFFFFF ? Server().Find(aId) : KErrNotFound;
		if (i < 0)
			return KErrNotFound;
		return Subscribed(aId) ? i : KErrPermissionDenied;
		}
	TInt QueueAction(TInt aIndex, TInt aAction)
		{
		CRegServer::TWin& w = Server().iWins[aIndex];
		CRegSession* owner = const_cast<CRegSession*>(w.iSession);
		const TInt r = owner->iActions.Append((w.iInfo.iId << 4) | aAction);
		if (r == KErrNone)
			owner->DeliverAction();
		return r;
		}
	TInt Owns(TInt aId) const
		{
		const TInt i = Server().Find(aId);
		return i >= 0 && Server().iWins[i].iSession == this ? i : KErrNotFound;
		}
	// raise + focus the top window of app aUid (RaiseApp, Open): its id, or KErrNotFound
	TInt RaiseUid(TInt32 aUid)
		{
		CRegServer& srv = Server();
		TInt i = KErrNotFound;
		for (TInt k = 0; aUid && k < srv.iWins.Count(); ++k)
			if (srv.iWins[k].iAppUid == aUid && (i < 0 || srv.iWins[k].iStack > srv.iWins[i].iStack))
				i = k;
		if (i < 0)
			return KErrNotFound;
		srv.iWins[i].iStack = ++srv.iStackTop;
		for (TInt k = 0; k < srv.iWins.Count(); ++k)
			srv.iWins[k].iInfo.iState &= ~EPheWinFocused;
		srv.iWins[i].iInfo.iState |= EPheWinFocused;
		const TInt id = srv.iWins[i].iInfo.iId;
		const TInt r = QueueAction(i, EPheWinActFocus);
		RDebug::Printf("[phewinreg] app %08x: window %d raised and focused (%d)", aUid, id, r);
		srv.Changed();
		return r == KErrNone ? id : r;
		}
	};

CSession2* CRegServer::NewSessionL(const TVersion& aVersion, const RMessage2&) const
	{
	if (!User::QueryVersionSupported(TVersion(1, 0, 0), aVersion))
		User::Leave(KErrNotSupported);
	return new (ELeave) CRegSession;
	}

void CRegServer::Changed()
	{
	++iSerial;
	for (TInt i = iWaiters.Count() - 1; i >= 0; --i)
		{
		CRegSession* s = iWaiters[i];
		s->Complete(iSerial);
		if (s->iNotify.IsNull())
			iWaiters.Remove(i);
		}
	}

// one app's 48x48 icon + mask. S^3 app icons are MIF (SVG) files that AppArc's GetAppIcon(uid, size, bitmap) cannot render (-5):
// AppArc names the file, AknIconUtils renders it (a MIF's first icon is 16384, its mask 16385; an MBM's are 0 and 1)
void CRegServer::LoadIconL(TPheWinApp& aApp, RApaLsSession& aLs)
	{
	HBufC* file = NULL;
	User::LeaveIfError(aLs.GetAppIcon(TUid::Uid(aApp.iUid), file));
	CleanupStack::PushL(file);
	CFbsBitmap* bmp = NULL;
	CFbsBitmap* mask = NULL;
	const TBool mif = file->Right(4).CompareF(_L(".mif")) == 0;
	AknIconUtils::CreateIconL(bmp, mask, *file, mif ? 16384 : 0, mif ? 16385 : 1);
	CleanupStack::PopAndDestroy(file);
	AknIconUtils::SetSize(bmp, TSize(48, 48), EAspectRatioPreserved);
	if (iIconBmps.Append(bmp) != KErrNone)
		{ delete bmp; delete mask; User::Leave(KErrNoMemory); }
	aApp.iIcon = bmp->Handle();
	if (mask && iIconBmps.Append(mask) == KErrNone)
		aApp.iIconMask = mask->Handle();
	}

static TInt ByCaption(const TPheWinApp& aA, const TPheWinApp& aB) { return aA.iCaption.CompareC(aB.iCaption); }

void CRegServer::BuildAppsL()
	{
	if (!iFbs)
		{
		User::LeaveIfError(RFbsSession::Connect());
		iFbs = ETrue;
		}
	RApaLsSession ls;
	User::LeaveIfError(ls.Connect());
	CleanupClosePushL(ls);
	User::LeaveIfError(RAknIconSrvClient::Connect());	// this program has no UI environment that did it: without it CreateIconL reads a null pointer
	User::LeaveIfError(ls.GetAllApps());
	TApaAppInfo info;
	TInt icons = 0, firstErr = KErrNone;
	for (TInt tries = 0; ; )
		{
		const TInt r = ls.GetNextApp(info);
		if (r == RApaLsSession::EAppListInvalid && tries++ < 20)		// (AppArc still scanning)
			{ User::After(100000); User::LeaveIfError(ls.GetAllApps()); continue; }
		if (r != KErrNone)
			break;
		TApaAppCapabilityBuf cap;
		if (ls.GetAppCapability(cap, info.iUid) != KErrNone || cap().iAppIsHidden)
			continue;
		TPheWinApp a;
		a.iUid = info.iUid.iUid;
		a.iCaption = info.iCaption.Left(a.iCaption.MaxLength());
		TRAPD(e, LoadIconL(a, ls));
		if (e == KErrNone)
			++icons;
		else if (firstErr == KErrNone)
			firstErr = e;
		iApps.AppendL(a);
		}
	CleanupStack::PopAndDestroy(&ls);
	iApps.Sort(TLinearOrder<TPheWinApp>(ByCaption));
	iAppsBuilt = ETrue;
	RDebug::Printf("[phewinreg] apps: %d launchable, %d with an icon (first icon error %d)", iApps.Count(), icons, firstErr);
	}

// a content-only update of window aId: every compositor waiting for one hears the new tick, those subscribed to the window hear which it is
void CRegServer::ContentChanged(TInt aId)
	{
	++iContentTicks;
	iSessionIter.SetToFirst();
	for (CSession2* s; (s = iSessionIter++) != NULL; )
		{
		CRegSession* r = static_cast<CRegSession*>(s);
		if (!r->iContentNotify.IsNull() && r->iContentSeen != iContentTicks)
			r->iContentNotify.Complete((TInt)iContentTicks);
		for (TInt i = 0; i < r->iSubs.Count(); ++i)
			if (r->iSubs[i].iId == aId)
				{
				r->iSubs[i].iNews = ETrue;
				r->DeliverContent();
				break;
				}
		}
	}

// a subscription to one of aOwner's windows changed: the owner, if it waits, hears its new serial (and then reads its windows)
void CRegServer::SubsChanged(const CRegSession* aOwner)
	{
	CRegSession* r = const_cast<CRegSession*>(aOwner);
	++r->iSubSerial;
	if (!r->iWatch.IsNull() && r->iWatchSeen != r->iSubSerial)
		r->iWatch.Complete(r->iSubSerial);
	}

// aFrame's subscription aSubIndex ends: the window's counts drop, its owner hears it
void CRegServer::Unsubscribe(CRegSession* aFrame, TInt aSubIndex)
	{
	const CRegSession::TSub s = aFrame->iSubs[aSubIndex];
	aFrame->iSubs.Remove(aSubIndex);
	const TInt i = Find(s.iId);
	if (i < 0)
		return;					// (the window went first)
	TPheWinInfo& w = iWins[i].iInfo;
	--w.iSubscribers;
	if (s.iMode == EPheWinComposite)
		--w.iComposited;
	RDebug::Printf("[phewinreg] window %d: %d subscribers (%d compositing)", w.iId, w.iSubscribers, w.iComposited);
	SubsChanged(iWins[i].iSession);
	Changed();
	}

void CRegServer::SessionClosed(CRegSession* aSession)
	{
	TBool removed = EFalse;
	for (TInt i = iWins.Count() - 1; i >= 0; --i)
		if (iWins[i].iSession == aSession)
			{
			RDebug::Printf("[phewinreg] window %d gone with its session", iWins[i].iInfo.iId);
			iWins.Remove(i);
			removed = ETrue;
			}
	aSession->iWatch = RMessagePtr2();
	aSession->iAction = RMessagePtr2();
	aSession->iContentNext = RMessagePtr2();
	aSession->iContentNotify = RMessagePtr2();		// (the kernel completes a closing session's messages)
	while (aSession->iSubs.Count())
		Unsubscribe(aSession, aSession->iSubs.Count() - 1);
	const TInt w = iWaiters.Find(aSession);
	if (w >= 0)
		iWaiters.Remove(w);
	if (removed)
		Changed();
	if (--iSessions == 0 && iWins.Count() == 0)
		CActiveScheduler::Stop();
	}

void CRegSession::ServiceL(const RMessage2& aMessage)
	{
	CRegServer& srv = Server();
	switch (aMessage.Function())
		{
	case EPheWinRegister:
	case EPheWinUpdate:
		{
		TPheWinInfoPckg p;
		aMessage.ReadL(0, p);
		TPheWinInfo& in = p();
		if (aMessage.Function() == EPheWinRegister)
			{
			CRegServer::TWin w;
			w.iInfo = in;
			w.iInfo.iId = srv.iNextId++;
			w.iInfo.iBitmap = 0;
			w.iInfo.iContentSerial = 0;
			w.iInfo.iDamage = TRect();
			w.iInfo.iGpuToken = 0;
			w.iInfo.iSubscribers = 0;
			w.iInfo.iComposited = 0;
			w.iInfo.iState &= ~EPheWinFocused;
			RThread client;
			RProcess proc;
			w.iInfo.iOwner = 0;
			if (aMessage.Client(client) == KErrNone)
				{
				if (client.Process(proc) == KErrNone)
					{
					w.iInfo.iOwner = (TUint)proc.Id().Id();
					proc.Close();
					}
				client.Close();
				}
			w.iSession = this;
			w.iStack = ++srv.iStackTop;
			w.iHints = TPheWinHints();
			w.iHints.iId = w.iInfo.iId;
			w.iAppUid = 0;
			w.iPingTick = 0;
			srv.iWins.AppendL(w);
			RDebug::Print(_L("[phewinreg] window %d registered: type %d, %dx%d, '%S'"), w.iInfo.iId, w.iInfo.iType,
				w.iInfo.iGeometry.Width(), w.iInfo.iGeometry.Height(), &w.iInfo.iTitle);
			aMessage.Complete(w.iInfo.iId);
			}
		else
			{
			const TInt i = Owns(in.iId);
			if (i < 0) { aMessage.Complete(KErrNotFound); return; }
			TPheWinInfo& cur = srv.iWins[i].iInfo;
			cur.iType = in.iType;
			cur.iTransientFor = in.iTransientFor;
			cur.iGeometry = in.iGeometry;
			cur.iState = (in.iState & ~EPheWinFocused) | (cur.iState & EPheWinFocused);
			cur.iTitle = in.iTitle;
			aMessage.Complete(KErrNone);
			}
		srv.Changed();
		return;
		}
	case EPheWinContent:
		{
		const TInt i = Owns(aMessage.Int0());
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		TPckgBuf<TRect> d;
		aMessage.ReadL(2, d);
		TPheWinInfo& cur = srv.iWins[i].iInfo;
		const TInt id = cur.iId;
		// a GPU window's next frame (same token, no bitmap) changes nothing a compositor has to re-read: only the content tick moves
		//; a new token or a bitmap is a registry change (the compositor lists again)
		const TBool contentOnly = aMessage.Int3() != 0 && aMessage.Int3() == cur.iGpuToken && aMessage.Int1() == 0;
		cur.iBitmap = aMessage.Int1();
		cur.iDamage = d();
		cur.iGpuToken = aMessage.Int3();
		++cur.iContentSerial;
		aMessage.Complete(cur.iSubscribers);		// how many subscribed to this window
		if (contentOnly)
			srv.ContentChanged(id);
		else
			srv.Changed();
		return;
		}
	case EPheWinRemove:
		{
		const TInt i = Owns(aMessage.Int0());
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		srv.iWins.Remove(i);
		aMessage.Complete(KErrNone);
		srv.Changed();
		return;
		}
	case EPheWinList:
		{
		const TInt n = srv.iWins.Count();
		const TInt room = aMessage.GetDesMaxLengthL(0) / (TInt)sizeof(TPheWinInfo);
		if (room < n) { aMessage.Complete(n); return; }
		HBufC8* buf = HBufC8::NewLC(n * sizeof(TPheWinInfo) + 1);
		TPtr8 b = buf->Des();
		srv.AppendStacked(b, 0, 0);
		const TInt listed = b.Length() / (TInt)sizeof(TPheWinInfo);
		aMessage.WriteL(0, b);
		CleanupStack::PopAndDestroy(buf);
		aMessage.Complete(listed);
		return;
		}
	case EPheWinNotify:
		if (!iNotify.IsNull()) { aMessage.Complete(KErrInUse); return; }
		iSeen = (TUint)aMessage.Int0();
		if (iSeen && iSeen != srv.iSerial) { aMessage.Complete((TInt)srv.iSerial); return; }	// it changed since the caller looked
		iNotify = aMessage;
		srv.iWaiters.AppendL(this);
		return;
	case EPheWinContentNotify:
		if (!iContentNotify.IsNull()) { aMessage.Complete(KErrInUse); return; }
		iContentSeen = (TUint)aMessage.Int0();
		if (iContentSeen && iContentSeen != srv.iContentTicks) { aMessage.Complete((TInt)srv.iContentTicks); return; }
		iContentNotify = aMessage;
		return;
	case EPheWinContentNext:
		if (!iContentNext.IsNull()) { aMessage.Complete(KErrInUse); return; }
		iContentNext = aMessage;
		DeliverContent();
		return;
	case EPheWinContentNextCancel:
		if (!iContentNext.IsNull())
			iContentNext.Complete(KErrCancel);
		aMessage.Complete(KErrNone);
		return;
	case EPheWinNotifyCancel:
		if (!iNotify.IsNull())
			iNotify.Complete(KErrCancel);
		{
		const TInt w = srv.iWaiters.Find(this);
		if (w >= 0) srv.iWaiters.Remove(w);
		}
		aMessage.Complete(KErrNone);
		return;
	case EPheWinWatchers:
		if (!iWatch.IsNull()) { aMessage.Complete(KErrInUse); return; }
		iWatchSeen = aMessage.Int0();
		if (iWatchSeen != iSubSerial) { aMessage.Complete(iSubSerial); return; }
		iWatch = aMessage;
		return;
	case EPheWinSubscribe:
		{
		const TInt id = aMessage.Int0(), mode = aMessage.Int1();
		if (mode < EPheWinUnsubscribe || mode > EPheWinComposite) { aMessage.Complete(KErrArgument); return; }
		const TInt i = srv.Find(id);
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		if (srv.iWins[i].iSession == this) { aMessage.Complete(KErrArgument); return; }	// (a frame does not subscribe to itself)
		TInt s = 0;
		while (s < iSubs.Count() && iSubs[s].iId != id)
			++s;
		if (s < iSubs.Count())
			{
			if (iSubs[s].iMode == mode) { aMessage.Complete(KErrNone); return; }
			srv.Unsubscribe(this, s);
			}
		if (mode != EPheWinUnsubscribe)
			{
			const TSub sub = { id, mode, EFalse };
			iSubs.AppendL(sub);
			TPheWinInfo& w = srv.iWins[i].iInfo;
			++w.iSubscribers;
			if (mode == EPheWinComposite)
				++w.iComposited;
			RDebug::Printf("[phewinreg] window %d: %d subscribers (%d compositing)", w.iId, w.iSubscribers, w.iComposited);
			srv.SubsChanged(srv.iWins[i].iSession);
			srv.Changed();
			}
		aMessage.Complete(KErrNone);
		return;
		}
	case EPheWinAction:
		{
		const TInt id = aMessage.Int0(), act = aMessage.Int1();
		if (act < EPheWinActClose || act > EPheWinActRaise || id <= 0 || id > 0x7FFFFFF) { aMessage.Complete(KErrArgument); return; }
		const TInt i = srv.Find(id);
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		TInt s = 0;
		while (s < iSubs.Count() && iSubs[s].iId != id)
			++s;
		if (s == iSubs.Count()) { aMessage.Complete(KErrPermissionDenied); return; }	// (only a frame that shows the window)
		CRegSession* owner = const_cast<CRegSession*>(srv.iWins[i].iSession);
		if (act == EPheWinActRaise)
			{
			srv.iWins[i].iStack = ++srv.iStackTop;
			srv.Changed();
			}
		if (act == EPheWinActFocus)		// the one focused window: the registry records it, everyone hears it through Notify
			{
			for (TInt k = 0; k < srv.iWins.Count(); ++k)
				srv.iWins[k].iInfo.iState &= ~EPheWinFocused;
			srv.iWins[i].iInfo.iState |= EPheWinFocused;
			srv.Changed();
			}
		const TInt r = owner->iActions.Append((id << 4) | act);
		if (r == KErrNone)
			{
			RDebug::Printf("[phewinreg] window %d: action %d for its owner", id, act);
			owner->DeliverAction();
			}
		aMessage.Complete(r);
		return;
		}
	case EPheWinPointer:
		{
		const TInt id = aMessage.Int0();
		const TInt i = id > 0 ? srv.Find(id) : KErrNotFound;
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		TInt s = 0;
		while (s < iSubs.Count() && iSubs[s].iId != id)
			++s;
		if (s == iSubs.Count()) { aMessage.Complete(KErrPermissionDenied); return; }	// (only a frame that shows the window)
		TPckgBuf<TPoint> pos;
		aMessage.ReadL(2, pos);
		CRegSession* owner = const_cast<CRegSession*>(srv.iWins[i].iSession);
		if (owner->iPointers.Count() >= KMaxPointers) { aMessage.Complete(KErrOverflow); return; }
		TPheWinPointer ev;
		ev.iId = id;  ev.iType = aMessage.Int1();  ev.iPos = pos();
		const TInt r = owner->iPointers.Append(ev);
		if (r == KErrNone)
			owner->DeliverPointer();
		aMessage.Complete(r);
		return;
		}
	case EPheWinSetHints:
		{
		TPheWinHintsPckg p;
		aMessage.ReadL(0, p);
		const TInt i = Owns(p().iId);
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		const TPheWinHints& in = p();
		if (in.iMinSize.iWidth < 0 || in.iMinSize.iHeight < 0 || in.iMaxSize.iWidth < 0 || in.iMaxSize.iHeight < 0
			|| (in.iMaxSize.iWidth && in.iMaxSize.iWidth < in.iMinSize.iWidth) || (in.iMaxSize.iHeight && in.iMaxSize.iHeight < in.iMinSize.iHeight))
			{ aMessage.Complete(KErrArgument); return; }
		TPheWinHints& h = srv.iWins[i].iHints;
		h.iMinSize = in.iMinSize;
		h.iMaxSize = in.iMaxSize;
		h.iPreferredSize = in.iPreferredSize;
		h.iIcon = in.iIcon;
		h.iRequested = TRect();
		aMessage.Complete(KErrNone);
		srv.Changed();
		return;
		}
	case EPheWinSetAppUid:
		{
		const TInt i = Owns(aMessage.Int0());
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		srv.iWins[i].iAppUid = aMessage.Int1();
		aMessage.Complete(KErrNone);
		srv.Changed();
		return;
		}
	case EPheWinRaiseApp:
		aMessage.Complete(RaiseUid(aMessage.Int0()));
		return;
	case EPheWinApps:
		{
		if (!srv.iAppsBuilt)
			srv.BuildAppsL();
		const TInt n = srv.iApps.Count();
		const TInt room = aMessage.GetDesMaxLengthL(0) / (TInt)sizeof(TPheWinApp);
		if (room < n) { aMessage.Complete(n); return; }
		HBufC8* buf = HBufC8::NewLC(n * sizeof(TPheWinApp) + 1);
		TPtr8 b = buf->Des();
		for (TInt k = 0; k < n; ++k)
			{
			TPheWinApp a = srv.iApps[k];
			a.iWindow = 0;
			for (TInt w = 0; w < srv.iWins.Count() && !a.iWindow; ++w)
				if (srv.iWins[w].iAppUid == a.iUid)
					a.iWindow = srv.iWins[w].iInfo.iId;
			b.Append((const TUint8*)&a, sizeof(a));
			}
		aMessage.WriteL(0, b);
		CleanupStack::PopAndDestroy(buf);
		aMessage.Complete(n);
		return;
		}
	case EPheWinOpen:
		{
		if (!srv.iAppsBuilt)
			srv.BuildAppsL();
		const TInt32 uid = aMessage.Int0();
		TInt k = 0;
		while (k < srv.iApps.Count() && srv.iApps[k].iUid != uid)
			++k;
		if (!uid || k == srv.iApps.Count()) { aMessage.Complete(KErrNotFound); return; }
		const TInt id = RaiseUid(uid);
		if (id > 0) { aMessage.Complete(id); return; }
		// not open: the launcher takes (or makes) a screen and starts the app there; the screen's publisher registers the window
		TFileName doc;
		const TInt dl = aMessage.GetDesLengthL(1);
		if (dl > 0 && dl <= doc.MaxLength())
			aMessage.ReadL(1, doc);
		RApaLsSession ls;
		User::LeaveIfError(ls.Connect());
		TApaAppInfo info;
		TInt r = ls.GetAppInfo(info, TUid::Uid(uid));
		ls.Close();
		if (r == KErrNone)
			{
			TParsePtrC exe(info.iFullName);
			HBufC* args = HBufC::NewLC(16 + exe.NameAndExt().Length() + doc.Length());
			TPtrC name = exe.NameAndExt();
			args->Des().Format(_L("window %S %S"), &name, &doc);
			RProcess p;
			r = p.Create(_L("phescreenlaunch.exe"), *args);
			if (r == KErrNone)
				{ p.Resume(); p.Close(); }
			CleanupStack::PopAndDestroy(args);
			}
		RDebug::Printf("[phewinreg] open app %08x: not open, launcher started (%d)", uid, r);
		aMessage.Complete(r);
		return;
		}
	case EPheWinAppUid:
		{
		const TInt i = srv.Find(aMessage.Int0());
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		TPckgBuf<TInt32> p(srv.iWins[i].iAppUid);
		aMessage.WriteL(1, p);
		aMessage.Complete(KErrNone);
		return;
		}
	case EPheWinHints:
		{
		const TInt i = srv.Find(aMessage.Int0());
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		TPheWinHintsPckg p(srv.iWins[i].iHints);
		if (p().iPingPending)
			{
			TInt period = 1000;
			HAL::Get(HAL::ENanoTickPeriod, period);		// us per nanokernel tick
			p().iPingAgeMs = (TInt)((TInt64)(User::NTickCount() - srv.iWins[i].iPingTick) * period / 1000);
			}
		aMessage.WriteL(1, p);
		aMessage.Complete(KErrNone);
		return;
		}
	case EPheWinResize:
		{
		const TInt i = FrameTarget(aMessage.Int0());
		if (i < 0) { aMessage.Complete(i); return; }
		TPckgBuf<TRect> rp;
		aMessage.ReadL(1, rp);
		TRect r = rp();
		r.Normalize();
		const TPheWinHints& h = srv.iWins[i].iHints;
		TSize sz = r.Size();
		if (sz.iWidth < h.iMinSize.iWidth) sz.iWidth = h.iMinSize.iWidth;
		if (sz.iHeight < h.iMinSize.iHeight) sz.iHeight = h.iMinSize.iHeight;
		if (h.iMaxSize.iWidth && sz.iWidth > h.iMaxSize.iWidth) sz.iWidth = h.iMaxSize.iWidth;
		if (h.iMaxSize.iHeight && sz.iHeight > h.iMaxSize.iHeight) sz.iHeight = h.iMaxSize.iHeight;
		if (sz.iWidth <= 0 || sz.iHeight <= 0) { aMessage.Complete(KErrArgument); return; }
		srv.iWins[i].iHints.iRequested = TRect(r.iTl, sz);
		aMessage.Complete(QueueAction(i, EPheWinActResize));
		return;
		}
	case EPheWinPing:
		{
		const TInt i = FrameTarget(aMessage.Int0());
		if (i < 0) { aMessage.Complete(i); return; }
		CRegServer::TWin& w = srv.iWins[i];
		const TInt r = QueueAction(i, EPheWinActPing);
		if (r == KErrNone && w.iHints.iPingPending++ == 0)
			w.iPingTick = User::NTickCount();
		aMessage.Complete(r);
		return;
		}
	case EPheWinPong:
		{
		const TInt i = Owns(aMessage.Int0());
		if (i < 0) { aMessage.Complete(KErrNotFound); return; }
		TPheWinHints& h = srv.iWins[i].iHints;
		const TBool was = h.iPingPending != 0;
		h.iPingPending = 0;		// one answer covers every ping before it (the owner was responsive when it read them)
		aMessage.Complete(KErrNone);
		if (was)
			srv.Changed();
		return;
		}
	case EPheWinPointerNotify:
		if (!iPointerMsg.IsNull()) { aMessage.Complete(KErrInUse); return; }
		iPointerMsg = aMessage;
		DeliverPointer();
		return;
	case EPheWinPointerCancel:
		if (!iPointerMsg.IsNull())
			iPointerMsg.Complete(KErrCancel);
		aMessage.Complete(KErrNone);
		return;
	case EPheWinActionNotify:
		if (!iAction.IsNull()) { aMessage.Complete(KErrInUse); return; }
		iAction = aMessage;
		DeliverAction();
		return;
	case EPheWinActionCancel:
		if (!iAction.IsNull())
			iAction.Complete(KErrCancel);
		aMessage.Complete(KErrNone);
		return;
	case EPheWinWatchersCancel:
		if (!iWatch.IsNull())
			iWatch.Complete(KErrCancel);
		aMessage.Complete(KErrNone);
		return;
	default:
		aMessage.Panic(KPheWinRegServer, 1);
		}
	}

static void RunL()
	{
	CActiveScheduler* as = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(as);
	CActiveScheduler::Install(as);
	CRegServer* srv = new (ELeave) CRegServer;
	CleanupStack::PushL(srv);
	const TInt r = srv->Start(KPheWinRegServer);
	if (r == KErrAlreadyExists) { RProcess::Rendezvous(r); CleanupStack::PopAndDestroy(2); return; }
	User::LeaveIfError(r);
	User::RenameThread(KPheWinRegServer);
	const TInt d = RProperty::Define(KPheWinRegPropertyUp, RProperty::EInt, TSecurityPolicy(TSecurityPolicy::EAlwaysPass), TSecurityPolicy(TSecureId(KPheWinRegPropertyCat)));
	const TInt u = RProperty::Set(TUid::Uid(KPheWinRegPropertyCat), KPheWinRegPropertyUp, 1);
	RProcess::Rendezvous(KErrNone);
	RDebug::Printf("[phewinreg] up (property %d %d)", d, u);
	CActiveScheduler::Start();
	RProperty::Set(TUid::Uid(KPheWinRegPropertyCat), KPheWinRegPropertyUp, 0);
	RDebug::Printf("[phewinreg] last session gone: exit");
	CleanupStack::PopAndDestroy(2);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TRAPD(err, RunL());
	if (err != KErrNone)
		RProcess::Rendezvous(err);
	delete cleanup;
	return err;
	}
