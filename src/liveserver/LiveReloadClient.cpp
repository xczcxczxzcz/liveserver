//
// liveserver
// Copyright (c) 2026 T. B. Licensed under the MIT License.
//

#include "LiveReloadClient.h"

#include "Helpers.h"

std::string liveserver::LiveReloadClient::script(const std::string& path) {
    return R"(
<script>
(() => {
  let socket;

  const cacheBust = (href) => {
    const url = new URL(href, location.href);
    url.searchParams.set("__liveserver", Date.now().toString());
    return url.href;
  };

  const hotReloadCss = (changedPath) => {
    let reloaded = false;

    document.querySelectorAll('link[rel~="stylesheet"]').forEach((link) => {
      const href = link.getAttribute("href");
      if (!href) return;

      const url = new URL(href, location.href);
      if (changedPath && url.pathname !== changedPath) return;

      const nextLink = link.cloneNode();
      nextLink.href = cacheBust(url.href);
      nextLink.onload = () => link.remove();
      link.after(nextLink);
      reloaded = true;
    });

    return reloaded;
  };

  const connect = () => {
    socket = new WebSocket("ws://" + location.host + ")" + path + R"(");

    socket.onmessage = (event) => {
      let message;
      try {
        message = JSON.parse(event.data);
      } catch {
        message = { type: "reload" };
      }

      if (
        message.type === "change" &&
        message.path &&
        message.path.endsWith(".css") &&
        hotReloadCss(message.path)
      ) {
        return;
      }

      location.reload();
    };

    socket.onclose = () => setTimeout(connect, 500);
  };

  connect();
})();
</script>
)";
}

std::string liveserver::LiveReloadClient::inject(std::string content, const std::string& path) {
    const std::string clientScript = script(path);
    const std::string lower = Helpers::toLower(content);
    const size_t bodyEnd = lower.rfind("</body>");
    if (bodyEnd != std::string::npos) {
        content.insert(bodyEnd, clientScript);
        return content;
    }

    content += clientScript;
    return content;
}
